// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DesktopShellWindow.qml — Root Window for tinexus-shell
// ============================================================================
import QtQuick
import QtQuick.Window

Window {
    id: rootWindow
    width: Screen.width > 0 ? Screen.width : 1920
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    // Dynamically expand window height when a flyout is open or closing, toast arrives, or AuraStatusCapsule expands
    readonly property bool shutdownActive: typeof bridge !== "undefined" && bridge.shutdownPhase !== "idle"
    readonly property bool anyFlyoutOpen: typeof bridge !== "undefined" && (
        bridge.logoMenuOpen || bridge.appMenuOpen || bridge.appGridOpen || bridge.calendarOpen || bridge.notificationsOpen ||
        bridge.volumeFlyoutOpen || bridge.brightnessFlyoutOpen || bridge.wifiFlyoutOpen ||
        bridge.auraHubOpen || bridge.clipboardHistoryOpen ||
        bridge.powerConfirmationOpen || bridge.powerMenuOpen || shutdownActive ||
        bridge.aptUpdateOpen || bridge.notchExpanded
    )
    readonly property bool anyNonGridFlyoutVisible: (typeof bridge !== "undefined" && (
        bridge.logoMenuOpen || bridge.appMenuOpen || bridge.calendarOpen || bridge.notificationsOpen ||
        bridge.volumeFlyoutOpen || bridge.brightnessFlyoutOpen || bridge.wifiFlyoutOpen ||
        bridge.auraHubOpen || bridge.clipboardHistoryOpen ||
        bridge.powerConfirmationOpen || bridge.powerMenuOpen || shutdownActive ||
        bridge.aptUpdateOpen || bridge.notchExpanded
    )) || statusPopoverHost.animatingVisible || logoFlyoutHost.animatingVisible ||
        appsFlyoutHost.animatingVisible || calFlyoutHost.animatingVisible ||
        notifFlyoutHost.animatingVisible || volFlyoutHost.animatingVisible ||
        briFlyoutHost.animatingVisible || wifiFlyoutHost.animatingVisible ||
        auraHubFlyoutHost.animatingVisible || clipFlyoutHost.animatingVisible ||
        powerDialogHost.animatingVisible || aptUpdateDialogHost.animatingVisible
    readonly property bool activeSpaceFullscreenNow: typeof bridge !== "undefined" && bridge.activeSpaceFullscreen
    readonly property bool fullscreenBarHidden: activeSpaceFullscreenNow && !anyNonGridFlyoutVisible && !(typeof bridge !== "undefined" && bridge.fullscreenBarPeeking)

    onAnyFlyoutOpenChanged: {
        if (!anyFlyoutOpen && activeSpaceFullscreenNow && !topBarHover.hovered) {
            fsPeekHideTimer.restart();
        }
    }
    onFullscreenBarHiddenChanged: {
        if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
            bridge.syncOverlayGeometry();
        }
    }

    // Keep fixed full-output layer height so Wayland swapchains never reallocate or flicker on AppGrid open/close;
    // main.cpp masks wl_surface input_region & blur strictly to the 32px TopBar + active flyouts.
    height: Screen.height > 0 ? Screen.height : 1080

    Shortcut {
        sequence: "Escape"
        enabled: rootWindow.anyFlyoutOpen && !(typeof bridge !== "undefined" && bridge.appGridOpen)
        onActivated: {
            if (typeof bridge !== "undefined") {
                if (bridge.shutdownPhase === "closing" || bridge.shutdownPhase === "blocked") {
                    bridge.cancelPowerAction();
                } else if (bridge.shutdownPhase === "idle") {
                    bridge.closeAllFlyouts();
                }
            }
        }
    }

    // Auto-dismiss open flyouts when shell window loses focus to an application window
    // Focus-loss auto-dismiss is owned by ShellFocusFilter in main.cpp (single shared grace timer).

    // Reusable GPU-composited flyout container (critically-damped slide/scale + opacity)
    // Underlying layer-shell window height stays fixed at 490 during the entire
    // open, dynamic content resize, and close settle lifecycle so Wayland never
    // reallocates buffers mid-animation and MultiEffect shadows never clip.
    component FlyoutHost: Item {
        id: host
        property bool open: false
        property bool delegateMotionToContent: false
        property bool absorbsCardInput: true
        property Item alignTrigger: null
        property bool alignCenter: false
        property real alignFallbackX: 8
        property alias sourceComponent: loader.sourceComponent
        property bool animatingVisible: open || (fadeOpacity > 0.005)
        property bool _maskSyncedAboveThreshold: false
        property real fadeOpacity: 0.0
        property real animScale: 0.97
        property real animOffsetY: -6.0
        readonly property real cardPad: (loader.item && loader.item.shadowPad !== undefined) ? loader.item.shadowPad : 0
        function preheat() { if (!loader.active) loader.active = true; }

        function updateAlignedX() {
            if (!alignTrigger) return;
            const cw = width > cardPad * 2 ? (width - cardPad * 2) : (loader.item ? loader.item.width - cardPad * 2 : 240);
            const pt = alignTrigger.mapToItem(container, 0, 0);
            const rawX = alignCenter
                ? (pt.x + alignTrigger.width * 0.5 - cw * 0.5)
                : pt.x;
            const maxX = Math.max(8, container.width - cw - 16);
            host.x = Math.min(maxX, Math.max(8, Math.round(rawX))) - cardPad;
        }

        width: loader.item ? loader.item.width : 0
        height: loader.item ? loader.item.height : 0
        visible: animatingVisible

        transformOrigin: Item.Top
        scale: host.delegateMotionToContent ? 1.0 : animScale
        opacity: fadeOpacity
        transform: Translate {
            y: host.delegateMotionToContent ? 0.0 : host.animOffsetY
        }

        function scheduleGeometrySync() {
            Qt.callLater(function() {
                if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                    bridge.syncOverlayGeometry();
                }
            });
        }

        ParallelAnimation {
            id: openAnim
            NumberAnimation {
                target: host
                property: "fadeOpacity"
                to: 1.0
                duration: 155
                easing.type: Easing.OutCubic
            }
            SpringAnimation {
                target: host
                property: "animScale"
                to: host.delegateMotionToContent ? host.animScale : 1.0
                spring: 6.2
                damping: 0.86
                epsilon: 0.001
            }
            SpringAnimation {
                target: host
                property: "animOffsetY"
                to: host.delegateMotionToContent ? host.animOffsetY : 0.0
                spring: 6.2
                damping: 0.86
                epsilon: 0.05
            }
        }

        ParallelAnimation {
            id: closeAnim
            NumberAnimation {
                target: host
                property: "fadeOpacity"
                to: 0.0
                duration: 115
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                target: host
                property: "animScale"
                to: 0.97
                duration: 115
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                target: host
                property: "animOffsetY"
                to: -6.0
                duration: 115
                easing.type: Easing.InCubic
            }
            onFinished: {
                if (!host.open) {
                    if (!host.keepPreheated) {
                        loader.active = false;
                    }
                    host.scheduleGeometrySync();
                }
            }
        }

        onFadeOpacityChanged: {
            const above = fadeOpacity > 0.005;
            if (above !== _maskSyncedAboveThreshold) {
                _maskSyncedAboveThreshold = above;
                host.scheduleGeometrySync();
            }
        }
        onAnimatingVisibleChanged: host.scheduleGeometrySync()
        onXChanged: host.scheduleGeometrySync()
        onYChanged: host.scheduleGeometrySync()
        onWidthChanged: if (host.open && host.alignTrigger) host.updateAlignedX()
        Connections {
            target: container
            function onWidthChanged() {
                if (host.open && host.alignTrigger) host.updateAlignedX()
            }
        }
        onAnimScaleChanged: if (!host.delegateMotionToContent) host.scheduleGeometrySync()
        onAnimOffsetYChanged: if (!host.delegateMotionToContent) host.scheduleGeometrySync()

        onOpenChanged: {
            if (open) {
                closeAnim.stop();
                loader.active = true;
                host.updateAlignedX();
                openAnim.restart();
                host.scheduleGeometrySync();
                Qt.callLater(function() {
                    if (host.open) {
                        host.updateAlignedX();
                        host.scheduleGeometrySync();
                    }
                });
            } else {
                openAnim.stop();
                if (fadeOpacity > 0.005) {
                    closeAnim.restart();
                } else {
                    fadeOpacity = 0.0;
                    animScale = 0.97;
                    animOffsetY = -6.0;
                    if (!keepPreheated) {
                        loader.active = false;
                    }
                    host.scheduleGeometrySync();
                }
            }
        }
        property bool keepPreheated: false

        Connections {
            target: loader.item
            function onWidthChanged() { host.scheduleGeometrySync(); }
            function onHeightChanged() { host.scheduleGeometrySync(); }
        }

        // Card-level input absorber: prevent internal card clicks/wheels from falling through to the z:-1 backdrop
        MouseArea {
            x: host.cardPad
            y: host.cardPad
            width: Math.max(0, host.width - host.cardPad * 2)
            height: Math.max(0, host.height - host.cardPad * 2)
            enabled: host.open && host.absorbsCardInput
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            onPressed: (mouse) => { mouse.accepted = true; }
            onWheel: (wheel) => { wheel.accepted = true; }
        }

        Loader {
            id: loader
            active: false
            onLoaded: host.scheduleGeometrySync()
        }
    }

    // Dedicated right-edge horizontal slide drawer host for Aura Hub (220ms OutCubic / 180ms InCubic)
    component RightDrawerHost: Item {
        id: drawerHost
        property bool open: false
        property bool absorbsCardInput: true
        property alias sourceComponent: drawerLoader.sourceComponent
        property bool animatingVisible: open || (fadeOpacity > 0.005)
        property real fadeOpacity: 0.0
        property real slideOffsetX: hiddenSlideX
        readonly property real hiddenSlideX: Math.max(360.0, (width > 0 ? width : 380.0) + 16.0)
        readonly property real cardPad: (drawerLoader.item && drawerLoader.item.shadowPad !== undefined) ? drawerLoader.item.shadowPad : 0

        width: drawerLoader.item ? drawerLoader.item.width : 0
        height: drawerLoader.item ? drawerLoader.item.height : 0
        visible: animatingVisible
        opacity: fadeOpacity

        transform: Translate {
            x: drawerHost.slideOffsetX
        }

        function scheduleGeometrySync() {
            Qt.callLater(function() {
                if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                    bridge.syncOverlayGeometry();
                }
            });
        }

        ParallelAnimation {
            id: drawerOpenAnim
            NumberAnimation {
                target: drawerHost
                property: "slideOffsetX"
                to: 0.0
                duration: 220
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: drawerHost
                property: "fadeOpacity"
                to: 1.0
                duration: 220
                easing.type: Easing.OutCubic
            }
        }

        ParallelAnimation {
            id: drawerCloseAnim
            NumberAnimation {
                target: drawerHost
                property: "slideOffsetX"
                to: drawerHost.hiddenSlideX
                duration: 180
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                target: drawerHost
                property: "fadeOpacity"
                to: 0.0
                duration: 180
                easing.type: Easing.InCubic
            }
            onFinished: {
                if (!drawerHost.open) {
                    drawerLoader.active = false;
                    drawerHost.slideOffsetX = drawerHost.hiddenSlideX;
                    drawerHost.scheduleGeometrySync();
                }
            }
        }

        onAnimatingVisibleChanged: drawerHost.scheduleGeometrySync()
        onXChanged: drawerHost.scheduleGeometrySync()
        onYChanged: drawerHost.scheduleGeometrySync()
        onSlideOffsetXChanged: drawerHost.scheduleGeometrySync()
        onFadeOpacityChanged: drawerHost.scheduleGeometrySync()

        onOpenChanged: {
            if (open) {
                drawerCloseAnim.stop();
                drawerLoader.active = true;
                if (fadeOpacity <= 0.005) {
                    slideOffsetX = hiddenSlideX;
                    fadeOpacity = 0.01;
                }
                Qt.callLater(function() {
                    if (drawerHost.open) {
                        drawerOpenAnim.restart();
                        drawerHost.scheduleGeometrySync();
                    }
                });
            } else {
                drawerOpenAnim.stop();
                if (fadeOpacity > 0.005) {
                    drawerCloseAnim.restart();
                } else {
                    fadeOpacity = 0.0;
                    slideOffsetX = hiddenSlideX;
                    drawerLoader.active = false;
                    drawerHost.scheduleGeometrySync();
                }
            }
        }

        Connections {
            target: drawerLoader.item
            function onWidthChanged() { drawerHost.scheduleGeometrySync(); }
            function onHeightChanged() { drawerHost.scheduleGeometrySync(); }
        }

        // Card-level input absorber: prevent internal drawer clicks/wheels from falling through to the z:-1 backdrop
        MouseArea {
            x: drawerHost.cardPad
            y: drawerHost.cardPad
            width: Math.max(0, drawerHost.width - drawerHost.cardPad * 2)
            height: Math.max(0, drawerHost.height - drawerHost.cardPad * 2)
            enabled: drawerHost.open && drawerHost.absorbsCardInput
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            onPressed: (mouse) => { mouse.accepted = true; }
            onWheel: (wheel) => { wheel.accepted = true; }
        }

        Loader {
            id: drawerLoader
            active: false
            onLoaded: drawerHost.scheduleGeometrySync()
        }
    }

    Item {
        id: container
        anchors.fill: parent

        // ── Backdrop Dismiss Area (Clicking outside flyouts dismisses them) ──
        MouseArea {
            anchors.fill: parent
            z: -1
            enabled: anyFlyoutOpen
            onPressed: {
                if (typeof bridge !== "undefined") {
                    bridge.closeAllFlyouts();
                }
            }
        }

        // ── 1px Top-Edge Peek Sensor (Reveals TopBar in Dedicated Fullscreen Spaces) ──
        Item {
            id: fullscreenPeekEdge
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 1
            z: 25
            visible: rootWindow.activeSpaceFullscreenNow && !rootWindow.anyFlyoutOpen

            HoverHandler {
                enabled: fullscreenPeekEdge.visible
                onHoveredChanged: {
                    if (hovered && typeof bridge !== "undefined") {
                        fsPeekHideTimer.stop();
                        bridge.setFullscreenBarPeeking(true);
                    }
                }
            }
        }

        Timer {
            id: fsPeekHideTimer
            interval: 450
            repeat: false
            onTriggered: {
                if (typeof bridge !== "undefined" &&
                    rootWindow.activeSpaceFullscreenNow &&
                    !topBarHover.hovered &&
                    !rootWindow.anyFlyoutOpen) {
                    bridge.setFullscreenBarPeeking(false);
                }
            }
        }

        // ── Top Bar (32px baseline, slides smoothly up off-screen in AppGrid or Fullscreen Space) ──
        TopBar {
            id: topBar
            z: 20
            readonly property bool appGridOpenNow: typeof bridge !== "undefined" && bridge && bridge.appGridOpen
            y: (appGridOpenNow || rootWindow.fullscreenBarHidden) ? -height : 0
            opacity: (appGridOpenNow || rootWindow.fullscreenBarHidden) ? 0.0 : 1.0
            anchors.left: parent.left
            anchors.right: parent.right
            Behavior on y { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
            Behavior on opacity { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }

            HoverHandler {
                id: topBarHover
                enabled: rootWindow.activeSpaceFullscreenNow
                onHoveredChanged: {
                    if (hovered) {
                        fsPeekHideTimer.stop();
                    } else if (!rootWindow.anyFlyoutOpen && typeof bridge !== "undefined" && bridge.fullscreenBarPeeking) {
                        fsPeekHideTimer.restart();
                    }
                }
            }
        }

        // ── Full-Screen Frosted App Grid Overview Host ──────────────
        Item {
            id: appGridOverlayHost
            z: 10
            anchors.fill: parent
            property bool open: typeof bridge !== "undefined" && bridge.appGridOpen
            property bool exitAnimating: false
            readonly property bool animatingVisible: open || exitAnimating
            visible: animatingVisible
            opacity: 1.0

            function scheduleGeometrySync() {
                Qt.callLater(function() {
                    if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                        bridge.syncOverlayGeometry();
                    }
                });
            }

            // Pre-warm AppGridOverview after shell settles so first open has zero QML load hitch
            Timer {
                id: appGridPreheatTimer
                interval: 450
                repeat: false
                running: true
                onTriggered: {
                    if (!appGridLoader.active) {
                        appGridLoader.active = true;
                    }
                }
            }

            onAnimatingVisibleChanged: {
                if (typeof bridge !== "undefined" && bridge && typeof bridge.setAppGridVisualOpen === "function") {
                    bridge.setAppGridVisualOpen(animatingVisible);
                }
                scheduleGeometrySync();
            }

            onOpenChanged: {
                if (open) {
                    exitAnimating = false;
                    appGridPreheatTimer.stop();
                    const wasActive = appGridLoader.active;
                    appGridLoader.active = true;
                    if (typeof bridge !== "undefined" && bridge && typeof bridge.setAppGridVisualOpen === "function") {
                        bridge.setAppGridVisualOpen(true);
                    }
                    if (wasActive && appGridLoader.item) {
                        appGridLoader.item.resetAndFocus();
                    }
                    scheduleGeometrySync();
                } else {
                    if (appGridLoader.item) {
                        exitAnimating = true;
                    } else {
                        exitAnimating = false;
                        if (typeof bridge !== "undefined" && bridge && typeof bridge.setAppGridVisualOpen === "function") {
                            bridge.setAppGridVisualOpen(false);
                        }
                        if (typeof bridge !== "undefined" && typeof bridge.syncAppGridBlurOpacity === "function") {
                            bridge.syncAppGridBlurOpacity(0.0, false);
                        }
                        scheduleGeometrySync();
                    }
                }
            }

            Loader {
                id: appGridLoader
                anchors.fill: parent
                active: false
                onLoaded: {
                    if (appGridOverlayHost.open && item) {
                        item.resetAndFocus();
                    }
                    appGridOverlayHost.scheduleGeometrySync();
                }
                sourceComponent: Component {
                    AppGridOverview {
                        id: appGridOverview
                        objectName: "appGridOverview"
                        anchors.fill: parent
                        visible: appGridOverlayHost.animatingVisible
                        topBarBottomOffset: 0
                        onExitCompleted: {
                            if (typeof bridge !== "undefined" && bridge && typeof bridge.setAppGridVisualOpen === "function") {
                                bridge.setAppGridVisualOpen(false);
                            }
                            appGridOverlayHost.exitAnimating = false;
                            appGridOverlayHost.scheduleGeometrySync();
                        }
                    }
                }
            }
        }

        // ── AuraStatusPopover Floating Dropdown Card ─────────────────
        FlyoutHost {
            id: statusPopoverHost
            delegateMotionToContent: true
            readonly property real pad: 72
            anchors.horizontalCenter: parent.horizontalCenter
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.notchExpanded
            sourceComponent: Component {
                AuraStatusPopover {
                    id: statusPopover
                    objectName: "auraStatusPopover"
                    visible: true
                }
            }
        }

        // ── Logo Menu Flyout (Lazy-loaded on open) ───────────────────
        FlyoutHost {
            id: logoFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            alignTrigger: topBar.logoTriggerItem
            alignCenter: false
            x: 8 - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.logoMenuOpen
            sourceComponent: Component {
                LogoMenuFlyout {
                    id: logoFlyout
                    objectName: "logoFlyout"
                    visible: true
                }
            }
        }

        // ── Applications Dropdown Flyout ─────────────────────────────
        FlyoutHost {
            id: appsFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            alignTrigger: topBar.appTriggerItem
            alignCenter: false
            x: 48 - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.appMenuOpen
            sourceComponent: Component {
                ApplicationsFlyout {
                    id: appsFlyout
                    objectName: "appsFlyout"
                    visible: true
                }
            }
        }

        // ── Calendar & Notifications Cards (centered under clock) ───
        FlyoutHost {
            id: calFlyoutHost
            delegateMotionToContent: true
            absorbsCardInput: false
            readonly property real pad: 72
            anchors.horizontalCenter: parent.horizontalCenter
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.calendarOpen
            sourceComponent: Component {
                CalendarFlyout {
                    id: calFlyout
                    objectName: "calFlyout"
                    visible: true
                    maxPanelHeight: Math.max(260, container.height - (topBar.height + 8) - 21)
                }
            }
        }

        // ── Notifications Flyout ─────────────────────────────────────
        FlyoutHost {
            id: notifFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            readonly property real cardW: width > pad * 2 ? (width - pad * 2) : 360
            alignTrigger: topBar.notifTriggerItem
            alignCenter: true
            x: (container.width - cardW - 16) - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.notificationsOpen
            sourceComponent: Component {
                NotificationFlyout {
                    id: notifFlyout
                    objectName: "notifFlyout"
                    visible: true
                }
            }
        }

        // ── Volume Flyout (JellyFluid v1 material-only motion) ──────
        FlyoutHost {
            id: volFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            readonly property real cardW: width > pad * 2 ? (width - pad * 2) : 272
            alignTrigger: topBar.volTriggerItem
            alignCenter: true
            x: (container.width - cardW - 40) - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.volumeFlyoutOpen
            sourceComponent: Component {
                VolumeFlyout {
                    id: volFlyout
                    objectName: "volFlyout"
                    visible: true
                }
            }
        }

        // ── Brightness Flyout ────────────────────────────────────────
        FlyoutHost {
            id: briFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            readonly property real cardW: width > pad * 2 ? (width - pad * 2) : 272
            alignTrigger: topBar.briTriggerItem
            alignCenter: true
            x: (container.width - cardW - 70) - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.brightnessFlyoutOpen
            sourceComponent: Component {
                BrightnessFlyout {
                    id: briFlyout
                    objectName: "briFlyout"
                    visible: true
                }
            }
        }

        // ── Wi-Fi Quick Flyout ───────────────────────────────────────
        FlyoutHost {
            id: wifiFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            readonly property real cardW: width > pad * 2 ? (width - pad * 2) : 336
            alignTrigger: topBar.wifiTriggerItem
            alignCenter: true
            x: (container.width - cardW - 48) - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.wifiFlyoutOpen
            sourceComponent: Component {
                WifiQuickFlyout {
                    id: wifiFlyout
                    objectName: "wifiFlyout"
                    visible: true
                }
            }
        }

        // ── Aura Hub Floating Tile Panel ─────────────────────────────
        RightDrawerHost {
            id: auraHubFlyoutHost
            absorbsCardInput: false
            readonly property real pad: 72
            readonly property real cardW: width > pad * 2 ? (width - pad * 2) : 288
            x: (container.width - cardW - 16) - pad
            y: topBar.height + 8 - pad
            open: typeof bridge !== "undefined" && bridge.auraHubOpen
            sourceComponent: Component {
                AuraHubFlyout {
                    id: auraHubFlyout
                    objectName: "auraHubFlyout"
                    visible: true
                }
            }
        }

        // ── Super+V Clipboard History Popover ───────────────────────
        FlyoutHost {
            id: clipFlyoutHost
            delegateMotionToContent: true
            readonly property real pad: 72
            anchors.horizontalCenter: parent.horizontalCenter
            y: 56 - pad
            open: typeof bridge !== "undefined" && bridge.clipboardHistoryOpen
            sourceComponent: Component {
                ClipboardHistoryFlyout {
                    id: clipboardFlyout
                    objectName: "clipboardFlyout"
                    visible: true
                    Component.onCompleted: forceActiveFocus()
                }
            }
        }

        // ── Power Confirmation Modal (JellyFluid v1 L3, pre-warmed for instant first open) ─
        Timer {
            id: powerDialogPreheatTimer
            interval: 650
            repeat: false
            running: true
            onTriggered: powerDialogHost.preheat()
        }

        FlyoutHost {
            id: powerDialogHost
            delegateMotionToContent: true
            keepPreheated: true
            readonly property real pad: 120
            anchors.horizontalCenter: parent.horizontalCenter
            y: 60 - pad
            open: typeof bridge !== "undefined" && (bridge.powerConfirmationOpen || bridge.powerMenuOpen || bridge.shutdownPhase === "closing" || bridge.shutdownPhase === "blocked")
            sourceComponent: Component {
                PowerConfirmationDialog {
                    id: powerDialog
                    objectName: "powerDialog"
                    visible: true
                }
            }
        }

        // ── APT Package Update Modal (JellyFluid v1 L3) ─────────────
        FlyoutHost {
            id: aptUpdateDialogHost
            delegateMotionToContent: true
            readonly property real pad: 120
            anchors.horizontalCenter: parent.horizontalCenter
            y: 52 - pad
            open: typeof bridge !== "undefined" && bridge.aptUpdateOpen
            sourceComponent: Component {
                AptUpdateDialog {
                    id: aptUpdateDialog
                    objectName: "aptUpdateDialog"
                    visible: true
                }
            }
        }

        // ── Notification Toast Overlay (Lazy-loaded when visible) ───
        Loader {
            id: notifToastLoader
            property bool wantToast: typeof bridge !== "undefined" && bridge.toastVisible && !bridge.notificationsOpen
            property bool keepAlive: false
            onWantToastChanged: {
                if (wantToast) {
                    keepAlive = true;
                }
            }
            anchors.right: parent.right
            anchors.rightMargin: 18
            y: 40
            active: wantToast || keepAlive
            visible: active
            onLoaded: {
                if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                    bridge.syncOverlayGeometry();
                }
            }
            sourceComponent: Component {
                NotificationToast {
                    id: notifToast
                    objectName: "notifToast"
                    wantVisible: notifToastLoader.wantToast
                    onDismissAnimationFinished: {
                        notifToastLoader.keepAlive = false;
                        if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                            bridge.syncOverlayGeometry();
                        }
                    }
                }
            }
        }

        // Screenshot Shutter Flash + Mini Fluid Diffusion Preview Card
        Loader {
            id: screenshotPreviewLoader
            property bool wantScreenshot: typeof bridge !== "undefined" && bridge.screenshotPreviewVisible
            property bool keepAlive: false
            onWantScreenshotChanged: {
                if (wantScreenshot) {
                    keepAlive = true;
                }
            }
            anchors.fill: parent
            z: 50
            active: wantScreenshot || keepAlive
            visible: active
            onLoaded: {
                if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                    bridge.syncOverlayGeometry();
                }
            }
            sourceComponent: Component {
                ScreenshotPreview {
                    id: screenshotPreview
                    wantVisible: screenshotPreviewLoader.wantScreenshot
                    onDismissAnimationFinished: {
                        screenshotPreviewLoader.keepAlive = false;
                        if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                            bridge.syncOverlayGeometry();
                        }
                    }
                }
            }
        }
    }

    // ── Fullscreen Shutdown / Restart / Log Out Curtain ─────────────
    // Matches Plymouth and compositor boot/login curtain visual spec exactly:
    // flat #191816, per-output sizing rule, 100° rounded-cap arc, 3 px on 32 px
    // ring, 14% white full track, 1.2 s per turn. Text only when closing.
    Rectangle {
        id: shutdownCurtain
        objectName: "shutdownCurtain"
        anchors.fill: parent
        z: 9999
        color: "#191816"
        visible: typeof bridge !== "undefined" && bridge.shutdownPhase === "executing"
        opacity: visible ? 1.0 : 0.0

        readonly property real uiScale: Math.max(0.72, Math.min(2.0, Math.min(width, height) / 1080.0))
        readonly property real logoPx: Math.round(84 * uiScale)
        readonly property real spinnerPx: Math.round(32 * uiScale)
        readonly property real offsetUpPx: Math.round(16 * uiScale)

        Behavior on opacity {
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }

        MouseArea {
            anchors.fill: parent
            enabled: shutdownCurtain.visible
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }

        Image {
            id: curtainLogo
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.round((parent.height - shutdownCurtain.logoPx) * 0.5 - shutdownCurtain.offsetUpPx)
            width: shutdownCurtain.logoPx
            height: shutdownCurtain.logoPx
            source: (typeof bridge !== "undefined" && bridge.logoUrl) ? bridge.logoUrl : ""
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        Text {
            id: curtainLabel
            anchors.horizontalCenter: parent.horizontalCenter
            y: curtainLogo.y + curtainLogo.height + Math.round(20 * shutdownCurtain.uiScale)
            text: {
                const act = (typeof bridge !== "undefined" && bridge.shutdownAction) ? bridge.shutdownAction : "shutdown";
                if (act === "reboot") return "Restarting...";
                if (act === "logout") return "Logging out...";
                return "Shutting down...";
            }
            color: "#F4F2ED"
            font.pixelSize: Math.round(18 * shutdownCurtain.uiScale)
            font.weight: Font.Medium
        }

        Canvas {
            id: curtainSpinner
            anchors.horizontalCenter: parent.horizontalCenter
            y: curtainLabel.y + curtainLabel.height + Math.round(24 * shutdownCurtain.uiScale)
            width: shutdownCurtain.spinnerPx
            height: shutdownCurtain.spinnerPx
            onWidthChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d");
                ctx.reset();
                const cx = width * 0.5;
                const cy = height * 0.5;
                const stroke = width * (3.0 / 32.0);
                const r = width * (13.5 / 32.0);
                const startRad = -Math.PI * 0.5;
                const sweepRad = (100.0 * Math.PI) / 180.0;
                ctx.lineWidth = stroke;
                ctx.lineCap = "round";
                ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.14);
                ctx.beginPath();
                ctx.arc(cx, cy, r, 0, Math.PI * 2);
                ctx.stroke();
                ctx.strokeStyle = "#F4F2ED";
                ctx.beginPath();
                ctx.arc(cx, cy, r, startRad, startRad + sweepRad);
                ctx.stroke();
            }
            RotationAnimator on rotation {
                running: shutdownCurtain.visible
                from: 0
                to: 360
                duration: 1200
                loops: Animation.Infinite
            }
        }
    }
}
