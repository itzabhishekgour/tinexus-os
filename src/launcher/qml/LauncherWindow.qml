// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LauncherWindow.qml — Tinexus Command Palette Launcher Window
// Ref: 05_UI_UX_GUIDELINES.md §4.2, §5.4, §5.5, §6.1, §6.4, §10.2
// ============================================================================
import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Shapes
import "../../common/qml"

Window {
    id: rootWindow

    readonly property int shadowPad: 120
    readonly property int screenH: Screen.height > 0 ? Screen.height : 1080
    readonly property int impactY: Math.round((height > 0 ? height : screenH) * 0.25)
    readonly property int maxAvailW: Math.max(320, (width > 0 ? width : (Screen.width > 0 ? Screen.width : 1920)) - 32)
    readonly property int maxAvailH: Math.max(180, (height > 0 ? height : screenH) - impactY - 24)
    readonly property int capsuleWidth: Math.min(620, maxAvailW)
    readonly property int capsuleHeight: 56
    readonly property int expandedWidth: Math.min(640, maxAvailW)
    readonly property bool hasResults: resultsList.count > 0
    readonly property int cardWidth: hasResults ? expandedWidth : capsuleWidth
    readonly property int cardHeight: hasResults ? Math.min(540, maxAvailH, capsuleHeight + 13 + resultsList.height + 14) : capsuleHeight
    readonly property int cardRadius: hasResults ? 18 : 28
    readonly property bool useReducedMotion: typeof bridge !== "undefined" && bridge.reducedMotion
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    // Full-screen transparent overlay enables frosted backdrop blur & click-outside dismiss
    width: Screen.width > 0 ? Screen.width : 1920
    height: Screen.height > 0 ? Screen.height : 1080
    color: "transparent"
    flags: Qt.FramelessWindowHint

    visible: false

    // Two-Stage "Liquid Drop" State & Focus Tracking
    property bool isOpen: false
    property real fallY: 28.0
    property real dropletOpacity: 0.0
    property real dropletScaleX: 1.0
    property real dropletScaleY: 1.0
    property real expandProgress: 0.0
    property real rippleProgress: 0.0
    property real rippleOpacity: 0.0
    property real smoothCardWidth: capsuleWidth
    property real smoothCardHeight: capsuleHeight
    property bool hasBeenActive: false
    property bool canDismiss: false
    property bool rowMenuOpen: false
    property int rowMenuIndex: -1
    property int pressedIndex: -1
    property real rowMenuX: 0
    property real rowMenuY: 0

    onCardWidthChanged: smoothCardWidth = cardWidth
    onCardHeightChanged: smoothCardHeight = cardHeight

    Behavior on smoothCardWidth {
        enabled: rootWindow.isOpen && !rootWindow.useReducedMotion && rootWindow.expandProgress > 0.95
        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
    }

    Behavior on smoothCardHeight {
        enabled: rootWindow.isOpen && !rootWindow.useReducedMotion && rootWindow.expandProgress > 0.95
        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
    }

    SequentialAnimation {
        id: liquidDropOpenSeq

        // Stage 1 (0ms -> 150ms): Gravity droplet fall from AuraStatusCapsule (y=28 -> y=28% screen)
        ParallelAnimation {
            NumberAnimation {
                target: rootWindow
                property: "fallY"
                from: 28.0
                to: rootWindow.impactY + 12.0
                duration: 150
                easing.type: Easing.InQuad
            }
            NumberAnimation {
                target: rootWindow
                property: "dropletScaleY"
                from: 0.95
                to: 1.22
                duration: 150
                easing.type: Easing.InQuad
            }
            NumberAnimation {
                target: rootWindow
                property: "dropletScaleX"
                from: 1.05
                to: 0.86
                duration: 150
                easing.type: Easing.InQuad
            }
        }

        // Stage 2 (150ms -> 380ms): Impact ripple + teardrop squash -> horizontal Tinexus Search capsule
        ParallelAnimation {
            NumberAnimation {
                target: rootWindow
                property: "rippleProgress"
                from: 0.0
                to: 1.0
                duration: 220
                easing.type: Easing.OutCubic
            }
            SequentialAnimation {
                NumberAnimation { target: rootWindow; property: "rippleOpacity"; from: 0.0; to: 0.42; duration: 25 }
                NumberAnimation { target: rootWindow; property: "rippleOpacity"; to: 0.0; duration: 195; easing.type: Easing.OutCubic }
            }
            NumberAnimation { target: rootWindow; property: "dropletScaleX"; to: 1.55; duration: 80; easing.type: Easing.OutQuad }
            NumberAnimation { target: rootWindow; property: "dropletScaleY"; to: 0.42; duration: 80; easing.type: Easing.OutQuad }
            NumberAnimation { target: rootWindow; property: "dropletOpacity"; to: 0.0; duration: 85; easing.type: Easing.OutQuad }
            SpringAnimation {
                target: rootWindow
                property: "expandProgress"
                to: 1.0
                spring: 6.0
                damping: 0.88
                epsilon: 0.001
            }
        }
    }

    SequentialAnimation {
        id: liquidDropCloseSeq

        NumberAnimation {
            target: rootWindow
            property: "expandProgress"
            to: 0.0
            duration: 135
            easing.type: Easing.InCubic
        }
        ParallelAnimation {
            NumberAnimation {
                target: rootWindow
                property: "fallY"
                from: rootWindow.impactY + 12.0
                to: 28.0
                duration: 105
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: rootWindow
                property: "dropletOpacity"
                from: 0.85
                to: 0.0
                duration: 105
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: rootWindow
                property: "dropletScaleX"
                from: 1.1
                to: 0.75
                duration: 105
            }
            NumberAnimation {
                target: rootWindow
                property: "dropletScaleY"
                from: 0.8
                to: 1.15
                duration: 105
            }
        }
        ScriptAction {
            script: {
                if (!rootWindow.isOpen) {
                    rootWindow.visible = false;
                    if (typeof bridge !== "undefined") {
                        bridge.query = "";
                    }
                }
            }
        }
    }

    Timer {
        id: activationGraceTimer
        interval: 350
        repeat: false
        onTriggered: {
            rootWindow.canDismiss = true;
        }
    }

    function openLauncher() {
        if (isOpen && visible) return;
        liquidDropCloseSeq.stop();
        liquidDropOpenSeq.stop();
        dismissTimer.stop();
        pressedIndex = -1;
        isOpen = true;
        visible = true;
        hasBeenActive = false;
        canDismiss = false;
        activationGraceTimer.restart();
        searchInput.text = "";
        if (typeof bridge !== "undefined") {
            bridge.query = "";
            bridge.notifyVisibilityChanged(true);
            if (useReducedMotion) {
                bridge.syncBlurRegion(Math.round((rootWindow.width - capsuleWidth) / 2.0),
                                      impactY, capsuleWidth, capsuleHeight, true, 28.0);
            } else {
                // Keep compositor blur hidden during Stage 1 teardrop fall (0ms -> 150ms).
                bridge.syncBlurRegion(0, 0, 0, 0, false, 0);
            }
        }
        smoothCardWidth = capsuleWidth;
        smoothCardHeight = capsuleHeight;
        if (useReducedMotion) {
            dropletOpacity = 0.0;
            rippleOpacity = 0.0;
            expandProgress = 1.0;
        } else {
            fallY = 28.0;
            dropletOpacity = 1.0;
            dropletScaleX = 1.0;
            dropletScaleY = 1.0;
            expandProgress = 0.0;
            rippleProgress = 0.0;
            rippleOpacity = 0.0;
            liquidDropOpenSeq.restart();
        }
        Qt.callLater(function() {
            rootWindow.requestActivate();
            searchInput.forceActiveFocus();
        });
    }

    function dismissLauncher() {
        if (!isOpen && !visible) return;
        rowMenuOpen = false;
        isOpen = false;
        hasBeenActive = false;
        canDismiss = false;
        activationGraceTimer.stop();
        liquidDropOpenSeq.stop();
        if (typeof bridge !== "undefined") {
            if (typeof bridge.cancelPendingAction === "function") {
                bridge.cancelPendingAction();
            }
            bridge.notifyVisibilityChanged(false);
        }
        if (useReducedMotion) {
            expandProgress = 0.0;
            dropletOpacity = 0.0;
            rootWindow.visible = false;
            if (typeof bridge !== "undefined") {
                bridge.query = "";
                bridge.syncBlurRegion(0, 0, 0, 0, false);
            }
        } else {
            rippleOpacity = 0.0;
            liquidDropCloseSeq.restart();
            dismissTimer.restart();
        }
    }

    Timer {
        id: dismissTimer
        interval: 280
        repeat: false
        onTriggered: {
            if (!rootWindow.isOpen && rootWindow.visible) {
                rootWindow.visible = false;
                if (typeof bridge !== "undefined") {
                    bridge.query = "";
                    bridge.syncBlurRegion(0, 0, 0, 0, false);
                }
            }
        }
    }

    onVisibleChanged: {
        if (visible) {
            if (!isOpen) {
                openLauncher();
            }
        } else {
            isOpen = false;
            hasBeenActive = false;
            canDismiss = false;
            activationGraceTimer.stop();
            liquidDropOpenSeq.stop();
            liquidDropCloseSeq.stop();
            dismissTimer.stop();
            if (typeof bridge !== "undefined") {
                bridge.notifyVisibilityChanged(false);
                bridge.syncBlurRegion(0, 0, 0, 0, false);
            }
        }
    }

    onActiveChanged: {
        if (active) {
            hasBeenActive = true;
        } else if (visible && hasBeenActive && canDismiss && !rowMenuOpen) {
            dismissLauncher();
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onCloseRequested() {
            if (rootWindow.visible && rootWindow.isOpen) {
                rootWindow.dismissLauncher();
            }
        }
    }

    Component.onCompleted: {
        if (visible) {
            openLauncher();
        }
    }

    // ── Frosted Fullscreen Backdrop & Click-Outside Dismiss ───────────────
    Rectangle {
        id: frostedBackdropScrim
        anchors.fill: parent
        color: rootWindow.isDark ? Qt.rgba(0.05, 0.07, 0.11, 0.18) : Qt.rgba(0.92, 0.90, 0.86, 0.18)
        opacity: (rootWindow.isOpen && (rootWindow.useReducedMotion || rootWindow.expandProgress > 0.01)) ? 1.0 : 0.0
        Behavior on opacity {
            enabled: !rootWindow.useReducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        // Gentle radial highlight behind Tinexus Search zone
        Rectangle {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: Math.round(-rootWindow.height * 0.12)
            width: Math.min(rootWindow.width, 960)
            height: 460
            radius: 230
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0.133, 0.827, 0.933, 0.07) }
                GradientStop { position: 0.5; color: Qt.rgba(0.506, 0.549, 0.973, 0.04) }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }
    }

    MouseArea {
        id: backdropDismissMouse
        anchors.fill: parent
        enabled: rootWindow.visible && rootWindow.isOpen
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        onClicked: rootWindow.dismissLauncher()
    }

    // ── Stage 1: Glowing Tinexus Liquid Drop from AuraStatusCapsule ────────
    Item {
        id: teardropItem
        width: 56
        height: 60
        x: (rootWindow.width - width) / 2.0
        y: rootWindow.fallY - 24.0
        opacity: rootWindow.dropletOpacity
        visible: opacity > 0.01 && rootWindow.visible && !rootWindow.useReducedMotion

        transform: Scale {
            origin.x: 28
            origin.y: 34
            xScale: rootWindow.dropletScaleX
            yScale: rootWindow.dropletScaleY
        }

        // Luminous Tinexus cyan-violet outer bloom aura
        Rectangle {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: 4
            width: 48
            height: 52
            radius: 24
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0.133, 0.827, 0.933, 0.34) }
                GradientStop { position: 0.55; color: Qt.rgba(0.506, 0.549, 0.973, 0.24) }
                GradientStop { position: 1.0; color: Qt.rgba(0.486, 0.227, 0.929, 0.0) }
            }
        }

        Shape {
            x: 12; y: 12
            width: 32
            height: 36
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Qt.rgba(0.49, 0.83, 0.99, 0.78)
                strokeWidth: 1.3
                fillGradient: RadialGradient {
                    centerX: 16; centerY: 23
                    focalX: 13; focalY: 18
                    centerRadius: 17
                    GradientStop { position: 0.0; color: "#22D3EE" }
                    GradientStop { position: 0.38; color: "#38BDF8" }
                    GradientStop { position: 0.72; color: "#818CF8" }
                    GradientStop { position: 1.0; color: "#312E81" }
                }

                PathSvg {
                    path: "M 16 1 C 16 1 28 15 28 24 C 28 30.627 22.627 36 16 36 C 9.373 36 4 30.627 4 24 C 4 15 16 1 16 1 Z"
                }
            }
        }

        // Specular catchlight & emerald-cyan bottom Fresnel caustic
        Rectangle {
            x: 20
            y: 28
            width: 5
            height: 8
            radius: 2.5
            rotation: -20
            color: Qt.rgba(1, 1, 1, 0.72)
        }
        Rectangle {
            x: 24
            y: 41
            width: 9
            height: 3
            radius: 1.5
            color: Qt.rgba(0.204, 0.827, 0.600, 0.75)
        }
    }

    // ── Stage 2: Dual-Ring Chromatic Splash Ripple ─────────────────────────
    Rectangle {
        id: impactRipple
        width: 48
        height: 48
        radius: 24
        x: (rootWindow.width - width) / 2.0
        y: rootWindow.impactY + (rootWindow.capsuleHeight - height) / 2.0
        color: "transparent"
        border.width: 2.0
        border.color: Qt.rgba(0.133, 0.827, 0.933, 0.85)
        scale: 0.4 + 2.2 * rootWindow.rippleProgress
        opacity: rootWindow.rippleOpacity
        visible: opacity > 0.01 && rootWindow.visible && !rootWindow.useReducedMotion

        Rectangle {
            anchors.centerIn: parent
            width: 34
            height: 34
            radius: 17
            color: "transparent"
            border.width: 1.2
            border.color: Qt.rgba(0.506, 0.549, 0.973, 0.72)
        }
    }

    // ── Stage 2: Expanding Tinexus Search Capsule (28x22 -> 620x56 -> results) ─
    Item {
        id: container
        readonly property real p: Math.max(0.0, Math.min(1.0, rootWindow.expandProgress))
        width: 28.0 + (rootWindow.smoothCardWidth - 28.0) * p
        height: 22.0 + (rootWindow.smoothCardHeight - 22.0) * p
        x: (rootWindow.width - width) / 2.0
        y: rootWindow.impactY + Math.max(0.0, (rootWindow.capsuleHeight - height) / 2.0)
        opacity: p > 0.01 ? Math.min(1.0, p * 4.5) : 0.0
        visible: opacity > 0.01

        // Swallow pointer clicks inside the search card so they never dismiss
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        }

        property bool blurSyncQueued: false

        function performBlurSync() {
            blurSyncQueued = false;
            if (typeof bridge === "undefined" || typeof bridge.syncBlurRegion !== "function") return;
            if (rootWindow.visible && (rootWindow.isOpen || liquidDropCloseSeq.running) &&
                container.visible && container.width >= 32 && container.height >= 22 &&
                container.opacity > 0.05 && rootWindow.expandProgress > 0.02) {
                bridge.syncBlurRegion(Math.round(container.x), Math.round(container.y),
                                      Math.max(1, Math.round(container.width)),
                                      Math.max(1, Math.round(container.height)), true, glassBg.cornerRadius);
                return;
            }
            bridge.syncBlurRegion(0, 0, 0, 0, false, 0);
        }

        function scheduleBlurSync() {
            if (!blurSyncQueued) {
                blurSyncQueued = true;
                Qt.callLater(performBlurSync);
            }
        }

        onXChanged: scheduleBlurSync()
        onYChanged: scheduleBlurSync()
        onWidthChanged: scheduleBlurSync()
        onHeightChanged: scheduleBlurSync()
        onOpacityChanged: scheduleBlurSync()
        onVisibleChanged: scheduleBlurSync()

        JellyFluid {
            id: glassBg
            anchors.fill: parent
            materialType: "launcher"
            jellyStyleV1: true
            elevation: 3
            darkMode: rootWindow.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: rootWindow.hasResults
                          ? Math.round(28 - 4 * Math.min(1.0, Math.max(0.0, (container.height - rootWindow.capsuleHeight) / 40.0)))
                          : Math.round(Math.min(28.0, container.height / 2.0))
            onCornerRadiusChanged: {
                container.scheduleBlurSync();
                borderSweepCanvas.requestPaint();
            }
            onWidthChanged: borderSweepCanvas.requestPaint()
            onHeightChanged: borderSweepCanvas.requestPaint()
            blurAmount: 36
            shadowEnabled: true
            traceLabel: "LauncherWindow"
        }

        // Animated Tinexus Spectral Light Sweep around Launcher perimeter
        Canvas {
            id: borderSweepCanvas
            anchors.fill: parent
            visible: container.visible && container.width > 40 && container.height > 20
            opacity: container.p

            property real sweepPhase: 0.0
            onSweepPhaseChanged: requestPaint()

            NumberAnimation on sweepPhase {
                from: 0.0
                to: Math.PI * 2.0
                duration: 4200
                loops: 1
                running: rootWindow.visible && rootWindow.isOpen && container.p > 0.35 &&
                         !rootWindow.useReducedMotion &&
                         !(typeof bridge !== "undefined" && bridge.confirmOpen)
            }

            onPaint: {
                var ctx = getContext("2d");
                if (!ctx || width <= 4 || height <= 4) return;
                ctx.clearRect(0, 0, width, height);

                var inset = 1.0;
                var w = width - inset * 2.0;
                var h = height - inset * 2.0;
                var r = Math.min(glassBg.cornerRadius, Math.min(w, h) * 0.5);

                var cx = width * 0.5;
                var cy = height * 0.5;
                var rad = Math.max(w, h) * 0.55;
                var dx = Math.cos(sweepPhase) * rad;
                var dy = Math.sin(sweepPhase) * rad;

                var grad = ctx.createLinearGradient(cx - dx, cy - dy, cx + dx, cy + dy);
                grad.addColorStop(0.0, "rgba(34, 211, 238, 0.08)");
                grad.addColorStop(0.32, "rgba(56, 189, 248, 0.25)");
                grad.addColorStop(0.55, "rgba(129, 140, 248, 0.78)");
                grad.addColorStop(0.76, "rgba(34, 211, 238, 0.92)");
                grad.addColorStop(0.90, "rgba(52, 211, 153, 0.60)");
                grad.addColorStop(1.0, "rgba(124, 58, 237, 0.14)");

                ctx.beginPath();
                ctx.roundedRect(inset, inset, w, h, r, r);
                ctx.lineWidth = 1.5;
                ctx.strokeStyle = grad;
                ctx.stroke();
            }
        }

        Item {
            id: clippedContentWrap
            anchors.fill: parent
            clip: true
            opacity: rootWindow.isOpen
                     ? Math.max(0.0, Math.min(1.0, (container.p - 0.56) / 0.44))
                     : Math.max(0.0, Math.min(1.0, (container.p - 0.68) / 0.32))

            Column {
                width: rootWindow.smoothCardWidth
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                spacing: 0

            // ── Search Input Row (Sleek Single-Line 620x56 Search Pill) ─────
            Item {
                id: searchBox
                width: parent.width
                height: rootWindow.capsuleHeight

                MouseArea {
                    anchors.fill: parent
                    z: -1
                    onClicked: searchInput.forceActiveFocus()
                }

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 12

                    Item {
                        width: 20
                        height: 20
                        anchors.verticalCenter: parent.verticalCenter

                        Rectangle {
                            x: 2
                            y: 2
                            width: 12
                            height: 12
                            radius: 6
                            color: "transparent"
                            border.width: 2
                            border.color: rootWindow.pal.glassTextSecondary
                        }
                        Rectangle {
                            x: 12.5
                            y: 12.5
                            width: 6
                            height: 2
                            radius: 1
                            rotation: 45
                            transformOrigin: Item.Left
                            color: rootWindow.pal.glassTextSecondary
                        }
                    }

                    Item {
                        width: parent.width - 84
                        height: parent.height
                        anchors.verticalCenter: parent.verticalCenter

                        Text {
                            text: "Tinexus Search"
                            color: rootWindow.pal.glassTextSecondary
                            font.pixelSize: 17
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !searchInput.text
                        }

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            verticalAlignment: TextInput.AlignVCenter
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 17
                            focus: true
                            selectByMouse: true
                            activeFocusOnTab: true

                            onTextChanged: {
                                if (typeof bridge !== "undefined" && bridge.query !== text) {
                                    bridge.query = text;
                                }
                            }

                            Keys.onPressed: function(event) {
                                if (typeof bridge === "undefined") return;

                                if (bridge.confirmOpen) {
                                    if (event.key === Qt.Key_Escape) {
                                        bridge.cancelPendingAction();
                                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                        bridge.confirmPendingAction();
                                        rootWindow.dismissLauncher();
                                    }
                                    event.accepted = true;
                                    return;
                                }

                                if (event.key === Qt.Key_Down) {
                                    bridge.selectNext();
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Up) {
                                    bridge.selectPrev();
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Tab) {
                                    bridge.tabComplete();
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                    bridge.launchSelected();
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Escape || ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_K)) {
                                    rootWindow.dismissLauncher();
                                    event.accepted = true;
                                } else if ((event.modifiers & (Qt.ControlModifier | Qt.AltModifier)) && event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                                    var idx = event.key - Qt.Key_1;
                                    bridge.launchIndex(idx);
                                    event.accepted = true;
                                }
                            }
                        }
                    }

                    Text {
                        text: "esc"
                        color: rootWindow.pal.glassTextSecondary
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            // Divider
            Rectangle {
                width: parent.width - 28
                anchors.horizontalCenter: parent.horizontalCenter
                height: 1
                color: rootWindow.pal.borderSubtle
                visible: typeof bridge !== "undefined" && bridge.hasResults
            }

            Item {
                width: parent.width
                height: 10
                visible: typeof bridge !== "undefined" && bridge.hasResults
            }

            // ── Search Results List (Scrollable ListView) ───────────
            ListView {
                id: resultsList
                width: parent.width - 28
                anchors.horizontalCenter: parent.horizontalCenter
                height: Math.min(380, Math.max(56, rootWindow.maxAvailH - rootWindow.capsuleHeight - 27), count * 56)
                clip: true
                spacing: 4
                model: typeof bridge !== "undefined" ? bridge.results : []
                currentIndex: typeof bridge !== "undefined" ? bridge.selectedIndex : 0
                highlightFollowsCurrentItem: true
                highlightMoveDuration: rootWindow.useReducedMotion ? 0 : 110
                highlightMoveVelocity: -1
                highlight: Item {
                    width: resultsList.width
                    height: 52
                    z: -1
                    Rectangle {
                        anchors.fill: parent
                        radius: 10
                        color: rootWindow.acc.primary
                    }
                }
                add: Transition {
                    enabled: !rootWindow.useReducedMotion
                    ParallelAnimation {
                        NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 90; easing.type: Easing.OutCubic }
                        NumberAnimation { property: "x"; from: 6; to: 0; duration: 90; easing.type: Easing.OutCubic }
                    }
                }
                onCountChanged: {
                    rootWindow.pressedIndex = -1;
                    container.scheduleBlurSync();
                }

                ScrollBar.vertical: ScrollBar {
                    policy: resultsList.contentHeight > resultsList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                Connections {
                    target: typeof bridge !== "undefined" ? bridge : null
                    function onSelectedIndexChanged() {
                        if (typeof bridge !== "undefined") {
                            resultsList.positionViewAtIndex(bridge.selectedIndex, ListView.Contain)
                        }
                    }
                    function onQueryChanged() {
                        if (typeof bridge !== "undefined" && searchInput.text !== bridge.query) {
                            searchInput.text = bridge.query
                        }
                    }
                }

                delegate: Rectangle {
                    id: resultRow
                    readonly property bool isSelected: (typeof bridge !== "undefined" && bridge.selectedIndex === index)

                    width: resultsList.width
                    height: 52
                    radius: 10
                    color: (!isSelected && rowMouse.containsMouse) ? rootWindow.pal.hoverFill : "transparent"
                    scale: (rootWindow.pressedIndex === index && !rootWindow.useReducedMotion) ? 0.96 : 1.0
                    Behavior on color { ColorAnimation { duration: 90; easing.type: Easing.OutCubic } }
                    Behavior on scale { enabled: !rootWindow.useReducedMotion; NumberAnimation { duration: 80; easing.type: Easing.OutCubic } }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 12
                        z: 1

                        // Real App Icon (Papirus via image://tinexus/) with crisp fallback
                        Item {
                            width: 34
                            height: 34
                            anchors.verticalCenter: parent.verticalCenter

                            Rectangle {
                                anchors.fill: parent
                                radius: 9
                                visible: !launcherRealIcon.visible
                                color: {
                                    if (modelData.kind === "Calculator") return "#F59E0B";
                                    if (modelData.kind === "Settings") return "#6366F1";
                                    if (modelData.kind === "File") return "#0EA5E9";
                                    if (modelData.kind === "Web") return "#10B981";
                                    if (modelData.kind === "Store") return "#22D3EE";
                                    return isSelected ? Qt.rgba(0, 0, 0, 0.20) : rootWindow.pal.hoverFill;
                                }
                            }

                            Image {
                                id: launcherRealIcon
                                anchors.centerIn: parent
                                width: 30
                                height: 30
                                source: (modelData.kind !== "Calculator" && modelData.iconUrl) ? modelData.iconUrl : ""
                                sourceSize.width: 64
                                sourceSize.height: 64
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                visible: source.toString().length > 0 && status === Image.Ready
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: !launcherRealIcon.visible
                                text: {
                                    if (modelData.kind === "Calculator") return "=";
                                    if (modelData.kind === "Settings") return "S";
                                    if (modelData.kind === "File") return "F";
                                    if (modelData.kind === "Web") return "W";
                                    if (modelData.kind === "Store") return "P";
                                    if (modelData.name.indexOf("Terminal") !== -1) return ">_";
                                    return modelData.name.length > 0 ? modelData.name.substring(0, 1).toUpperCase() : "A";
                                }
                                color: (modelData.kind === "Calculator" || modelData.kind === "Settings" ||
                                        modelData.kind === "File" || modelData.kind === "Web" || modelData.kind === "Store")
                                       ? "#FFFFFF"
                                       : (isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary)
                                font.family: "Inter"
                                font.bold: true
                                font.pixelSize: 14
                            }
                        }

                        // Text Column
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 178
                            spacing: 2

                            Text {
                                text: modelData.name
                                color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 14
                                font.bold: true
                                elide: Text.ElideRight
                                width: parent.width
                            }

                            Text {
                                text: modelData.description
                                color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.glassTextSecondary
                                opacity: isSelected ? 0.85 : 1.0
                                font.family: "Inter"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }

                        // Right Badges (Pin button + Alt+1..9 / Enter badge)
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Rectangle {
                                id: pinBtn
                                width: 22
                                height: 22
                                radius: 6
                                anchors.verticalCenter: parent.verticalCenter
                                visible: (rowMouse.containsMouse || isSelected) &&
                                         modelData.kind !== "Calculator" &&
                                         modelData.kind !== "Store" &&
                                         modelData.kind !== "Settings" &&
                                         modelData.kind !== "File" &&
                                         modelData.kind !== "Web"
                                color: pinMouse.containsMouse
                                       ? rootWindow.pal.pressedFill
                                       : (isSelected ? Qt.rgba(0, 0, 0, 0.18) : rootWindow.pal.hoverFill)
                                border.color: isSelected ? Qt.rgba(1, 1, 1, 0.22) : rootWindow.pal.borderSubtle
                                border.width: 1

                                // Crisp geometric pin glyph (avoids missing emoji glyphs)
                                Item {
                                    anchors.centerIn: parent
                                    width: 10
                                    height: 12

                                    Rectangle {
                                        x: 2; y: 1; width: 6; height: 2; radius: 1
                                        color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                                    }
                                    Rectangle {
                                        x: 3; y: 3; width: 4; height: 4
                                        color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                                        opacity: 0.85
                                    }
                                    Rectangle {
                                        x: 1; y: 7; width: 8; height: 1.5; radius: 0.75
                                        color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                                    }
                                    Rectangle {
                                        x: 4.5; y: 8.5; width: 1.2; height: 3; radius: 0.6
                                        color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                                    }
                                }

                                MouseArea {
                                    id: pinMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: function(mouse) {
                                        mouse.accepted = true;
                                        if (typeof bridge !== "undefined") {
                                            bridge.pinToDock(index);
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                id: badgeRect
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(index < 9 ? 44 : 58, badgeText.implicitWidth + 12)
                                height: 22
                                radius: 6
                                color: isSelected ? Qt.rgba(0, 0, 0, 0.16) : rootWindow.pal.hoverFill
                                border.color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.borderHairline
                                border.width: 1

                                Text {
                                    id: badgeText
                                    anchors.centerIn: parent
                                    text: index < 9 ? ("Alt+" + (index + 1)) : (isSelected ? "↵ Enter" : "Enter")
                                    color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.glassTextSecondary
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        z: 0
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                if (typeof bridge !== "undefined") {
                                    var canPin = (modelData.kind !== "Calculator" &&
                                                  modelData.kind !== "Store" &&
                                                  modelData.kind !== "Settings" &&
                                                  modelData.kind !== "File" &&
                                                  modelData.kind !== "Web");
                                    var canNewWin = bridge.canOpenNewWindowIndex(index);
                                    var canUninst = bridge.canUninstallIndex(index);
                                    if (!canNewWin && !canPin && !canUninst) return;
                                    var pt = rowMouse.mapToItem(rootWindow.contentItem, mouse.x, mouse.y);
                                    rootWindow.rowMenuIndex = index;
                                    rootWindow.rowMenuX = pt.x;
                                    rootWindow.rowMenuY = pt.y;
                                    rootWindow.rowMenuOpen = true;
                                }
                            } else {
                                if (typeof bridge !== "undefined") {
                                    rootWindow.pressedIndex = index;
                                    bridge.launchIndex(index);
                                    if (!bridge.confirmOpen) {
                                        rootWindow.dismissLauncher();
                                    } else {
                                        rootWindow.pressedIndex = -1;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        }
    }

    // ── Centered System Power Confirmation Modal ───────────────────────────
    Item {
        id: launcherConfirmOverlay
        anchors.fill: parent
        z: 100
        visible: typeof bridge !== "undefined" && bridge.confirmOpen

        MouseArea {
            anchors.fill: parent
            onClicked: {
                if (typeof bridge !== "undefined") bridge.cancelPendingAction();
                searchInput.forceActiveFocus();
            }
        }

        Item {
            anchors.centerIn: parent
            width: 380
            height: 178

            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            // Plain modal card over dim backdrop (no stacked JellyFluid)
            Rectangle {
                anchors.fill: parent
                radius: 18
                color: rootWindow.pal.bgCard
                border.color: rootWindow.pal.borderHairline
                border.width: 1
            }

            Column {
                anchors.fill: parent
                anchors.margins: 22
                spacing: 10

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: (typeof bridge !== "undefined" && bridge.confirmTitle) ? bridge.confirmTitle : ""
                    color: rootWindow.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 16
                    font.bold: true
                }

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: (typeof bridge !== "undefined" && bridge.confirmMessage) ? bridge.confirmMessage : ""
                    color: rootWindow.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                }

                Item { width: 1; height: 6 }

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 14

                    Rectangle {
                        width: 116
                        height: 34
                        radius: 8
                        color: launcherCancelMouse.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: rootWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }

                        MouseArea {
                            id: launcherCancelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.cancelPendingAction();
                                searchInput.forceActiveFocus();
                            }
                        }
                    }

                    Rectangle {
                        width: 124
                        height: 34
                        radius: 8
                        color: (typeof bridge !== "undefined" && bridge.confirmDanger)
                               ? (launcherConfirmMouse.containsMouse ? "#B91C1C" : "#DC2626")
                               : (launcherConfirmMouse.containsMouse ? rootWindow.acc.hover : rootWindow.acc.primary)

                        Text {
                            anchors.centerIn: parent
                            text: (typeof bridge !== "undefined" && bridge.confirmButtonLabel) ? bridge.confirmButtonLabel : "Confirm"
                            color: (typeof bridge !== "undefined" && bridge.confirmDanger) ? "#FFFFFF" : rootWindow.acc.btn_text
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.bold: true
                        }

                        MouseArea {
                            id: launcherConfirmMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.confirmPendingAction();
                                    rootWindow.dismissLauncher();
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Row Right-Click Context Menu (Pin / Uninstall) ─────────────────────
    TinexusContextMenu {
        id: launcherRowMenu
        menuOpen: rootWindow.rowMenuOpen
        anchorX: rootWindow.rowMenuX
        anchorY: rootWindow.rowMenuY
        darkMode: rootWindow.isDark
        accentColor: rootWindow.acc.primary
        accentBtnText: rootWindow.acc.btn_text
        compositorBlurActive: false
        onCloseRequested: {
            rootWindow.rowMenuOpen = false;
            searchInput.forceActiveFocus();
        }
        items: {
            if (!rootWindow.rowMenuOpen || typeof bridge === "undefined") return [];
            var out = [];
            if (bridge.canOpenNewWindowIndex(rootWindow.rowMenuIndex)) {
                out.push({ id: "new_window", label: qsTr("New Window") });
            }
            out.push({ id: "pin", label: qsTr("Pin to Dock") });
            if (bridge.canUninstallIndex(rootWindow.rowMenuIndex)) {
                out.push({ separator: true });
                out.push({ id: "uninstall", label: qsTr("Uninstall"), danger: true });
            }
            return out;
        }
        onItemTriggered: function(itemId) {
            if (typeof bridge === "undefined") return;
            if (itemId === "new_window") {
                bridge.openNewWindowIndex(rootWindow.rowMenuIndex);
                rootWindow.dismissLauncher();
            } else if (itemId === "pin") {
                bridge.pinToDock(rootWindow.rowMenuIndex);
            } else if (itemId === "uninstall") {
                bridge.uninstallIndex(rootWindow.rowMenuIndex);
            }
        }
    }
}
