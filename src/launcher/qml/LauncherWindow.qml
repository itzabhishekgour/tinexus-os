// ============================================================================
// LauncherWindow.qml — Spotlight-style Command Palette Launcher Window
// Ref: 05_UI_UX_GUIDELINES.md §4.2, §5.4, §5.5, §6.1, §6.4, §10.2
// ============================================================================
import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Shapes
import "../../common/qml"

Window {
    id: rootWindow

    readonly property int shadowPad: 24
    readonly property int screenH: Screen.height > 0 ? Screen.height : 1080
    readonly property int impactY: Math.round(screenH * 0.28)
    readonly property int capsuleWidth: 620
    readonly property int capsuleHeight: 56
    readonly property int expandedWidth: 640
    readonly property bool hasResults: resultsList.count > 0
    readonly property int cardWidth: hasResults ? expandedWidth : capsuleWidth
    readonly property int cardHeight: hasResults ? Math.min(540, capsuleHeight + 13 + resultsList.height + 14) : capsuleHeight
    readonly property int cardRadius: hasResults ? 18 : 28
    readonly property bool useReducedMotion: typeof bridge !== "undefined" && bridge.reducedMotion

    // Fixed surface geometry prevents Wayland swapchain reallocation while morphing
    width: expandedWidth + shadowPad * 2
    height: impactY + 540 + shadowPad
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

        // Stage 1 (0ms -> 150ms): Gravity droplet fall from AuraNotch (y=28 -> y=28% screen)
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

        // Stage 2 (150ms -> 380ms): Impact ripple + teardrop squash -> horizontal Spotlight capsule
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
        liquidDropCloseSeq.stop();
        liquidDropOpenSeq.stop();
        dismissTimer.stop();
        isOpen = true;
        visible = true;
        hasBeenActive = false;
        canDismiss = false;
        activationGraceTimer.restart();
        searchInput.text = "";
        if (typeof bridge !== "undefined") {
            bridge.query = "";
            bridge.notifyVisibilityChanged(true);
            bridge.syncBlurRegion(0, 0, 0, 0, false);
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
        isOpen = false;
        hasBeenActive = false;
        canDismiss = false;
        activationGraceTimer.stop();
        liquidDropOpenSeq.stop();
        if (typeof bridge !== "undefined") {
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
        } else if (visible && hasBeenActive && canDismiss) {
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

    // ── Stage 1: Falling Liquid Teardrop (💧) from AuraNotch (blur OFF) ─
    Item {
        id: teardropItem
        width: 28
        height: 34
        x: (rootWindow.width - width) / 2.0
        y: rootWindow.fallY - 12.0
        opacity: rootWindow.dropletOpacity
        visible: opacity > 0.01 && rootWindow.visible && !rootWindow.useReducedMotion

        transform: Scale {
            origin.x: 14
            origin.y: 22
            xScale: rootWindow.dropletScaleX
            yScale: rootWindow.dropletScaleY
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Qt.rgba(1, 1, 1, 0.36)
                strokeWidth: 1.0
                fillGradient: RadialGradient {
                    centerX: 14; centerY: 22
                    focalX: 11; focalY: 18
                    centerRadius: 15
                    GradientStop { position: 0.0; color: Qt.rgba(0.24, 0.28, 0.40, 0.94) }
                    GradientStop { position: 0.65; color: Qt.rgba(0.11, 0.13, 0.20, 0.95) }
                    GradientStop { position: 1.0; color: Qt.rgba(0.06, 0.07, 0.12, 0.96) }
                }

                PathSvg {
                    path: "M 14 1 C 14 1 25 14 25 22 C 25 28.075 20.075 33 14 33 C 7.925 33 3 28.075 3 22 C 3 14 14 1 14 1 Z"
                }
            }
        }

        // Specular catchlight inside droplet bulb
        Rectangle {
            x: 8
            y: 17
            width: 5
            height: 7
            radius: 2.5
            rotation: -18
            color: Qt.rgba(1, 1, 1, 0.45)
        }
    }

    // ── Stage 2: Impact Splash Ripple Ring ───────────────────────────────
    Rectangle {
        id: impactRipple
        width: 44
        height: 44
        radius: 22
        x: (rootWindow.width - width) / 2.0
        y: rootWindow.impactY + (rootWindow.capsuleHeight - height) / 2.0
        color: "transparent"
        border.width: 1.5
        border.color: Qt.rgba(0.65, 0.85, 1.0, 0.78)
        scale: 0.4 + 2.0 * rootWindow.rippleProgress
        opacity: rootWindow.rippleOpacity
        visible: opacity > 0.01 && rootWindow.visible && !rootWindow.useReducedMotion
    }

    // ── Stage 2: Expanding Spotlight Capsule (28x22 -> 620x56 -> results) ─
    Item {
        id: container
        readonly property real p: Math.max(0.0, Math.min(1.0, rootWindow.expandProgress))
        width: 28.0 + (rootWindow.smoothCardWidth - 28.0) * p
        height: 22.0 + (rootWindow.smoothCardHeight - 22.0) * p
        x: (rootWindow.width - width) / 2.0
        y: rootWindow.impactY + Math.max(0.0, (rootWindow.capsuleHeight - height) / 2.0)
        opacity: p > 0.01 ? Math.min(1.0, p * 4.5) : 0.0
        visible: opacity > 0.01

        function scheduleBlurSync() {
            if (typeof bridge === "undefined" || typeof bridge.syncBlurRegion !== "function") return;
            const vis = rootWindow.visible && container.visible && container.width >= 48 &&
                        container.opacity > 0.1 && rootWindow.expandProgress > 0.02;
            if (!vis) {
                bridge.syncBlurRegion(0, 0, 0, 0, false, 0);
                return;
            }
            bridge.syncBlurRegion(Math.round(container.x), Math.round(container.y),
                                  Math.max(1, Math.round(container.width)),
                                  Math.max(1, Math.round(container.height)), true, glassBg.cornerRadius);
        }

        onXChanged: scheduleBlurSync()
        onYChanged: scheduleBlurSync()
        onWidthChanged: scheduleBlurSync()
        onHeightChanged: scheduleBlurSync()
        onOpacityChanged: scheduleBlurSync()
        onVisibleChanged: scheduleBlurSync()

        LiquidGlass {
            id: glassBg
            anchors.fill: parent
            materialType: "launcher"
            cornerRadius: rootWindow.hasResults
                          ? Math.round(28 - 10 * Math.min(1.0, Math.max(0.0, (container.height - rootWindow.capsuleHeight) / 40.0)))
                          : Math.round(Math.min(28.0, container.height / 2.0))
            onCornerRadiusChanged: container.scheduleBlurSync()
            blurAmount: 36
            fluidOpacity: 0.68
            topSpecularOpacity: 0.18
            shadowEnabled: true
            tintColor: "#14151B"
            fallbackColor: "#14151B"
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

            // ── Search Input Row (Sleek Single-Line 620x56 Spotlight Pill) ──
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

                    Text {
                        text: "⌕"
                        color: Qt.rgba(1, 1, 1, 0.55)
                        font.pixelSize: 22
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Item {
                        width: parent.width - 84
                        height: parent.height
                        anchors.verticalCenter: parent.verticalCenter

                        Text {
                            text: "Tinexus Search"
                            color: Qt.rgba(1, 1, 1, 0.35)
                            font.pixelSize: 17
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !searchInput.text
                        }

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            verticalAlignment: TextInput.AlignVCenter
                            color: "#FFFFFF"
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
                        color: Qt.rgba(1, 1, 1, 0.30)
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
                color: Qt.rgba(1, 1, 1, 0.08)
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
                height: Math.min(380, count * 56)
                clip: true
                spacing: 4
                model: typeof bridge !== "undefined" ? bridge.results : []
                currentIndex: typeof bridge !== "undefined" ? bridge.selectedIndex : 0
                onCountChanged: container.scheduleBlurSync()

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
                    color: isSelected ? "#0A84FF" : (rowMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.06) : "transparent")
                    Behavior on color { ColorAnimation { duration: 90; easing.type: Easing.OutCubic } }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 12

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
                                    if (modelData.kind === "Calculator") return "#FF9F0A";
                                    if (modelData.kind === "Store") return "#30B0C7";
                                    if (modelData.name.indexOf("Firefox") !== -1) return "#EA580C";
                                    return isSelected ? Qt.rgba(1, 1, 1, 0.25) : "#252834";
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
                                    if (modelData.kind === "Store") return "S";
                                    if (modelData.name.indexOf("Terminal") !== -1) return ">_";
                                    return modelData.name.length > 0 ? modelData.name.substring(0, 1).toUpperCase() : "A";
                                }
                                color: "#FFFFFF"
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
                                color: "#FFFFFF"
                                font.family: "Inter"
                                font.pixelSize: 14
                                font.bold: true
                                elide: Text.ElideRight
                                width: parent.width
                            }

                            Text {
                                text: modelData.description
                                color: isSelected ? Qt.rgba(1, 1, 1, 0.85) : Qt.rgba(1, 1, 1, 0.50)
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
                                visible: (rowMouse.containsMouse || isSelected) && modelData.kind !== "Calculator" && modelData.kind !== "Store"
                                color: pinMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.28) : Qt.rgba(1, 1, 1, 0.14)
                                border.color: Qt.rgba(1, 1, 1, 0.16)
                                border.width: 1

                                // Crisp geometric pin glyph (avoids missing emoji glyphs)
                                Item {
                                    anchors.centerIn: parent
                                    width: 10
                                    height: 12

                                    Rectangle {
                                        x: 2; y: 1; width: 6; height: 2; radius: 1
                                        color: "#FFFFFF"
                                    }
                                    Rectangle {
                                        x: 3; y: 3; width: 4; height: 4
                                        color: Qt.rgba(1, 1, 1, 0.85)
                                    }
                                    Rectangle {
                                        x: 1; y: 7; width: 8; height: 1.5; radius: 0.75
                                        color: "#FFFFFF"
                                    }
                                    Rectangle {
                                        x: 4.5; y: 8.5; width: 1.2; height: 3; radius: 0.6
                                        color: "#FFFFFF"
                                    }
                                }

                                MouseArea {
                                    id: pinMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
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
                                color: isSelected ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(1, 1, 1, 0.10)
                                border.color: Qt.rgba(1, 1, 1, isSelected ? 0.28 : 0.12)
                                border.width: 1

                                Text {
                                    id: badgeText
                                    anchors.centerIn: parent
                                    text: index < 9 ? ("Alt+" + (index + 1)) : (isSelected ? "↵ Enter" : "Enter")
                                    color: isSelected ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.72)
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
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                if (typeof bridge !== "undefined") {
                                    bridge.pinToDock(index);
                                }
                            } else {
                                if (typeof bridge !== "undefined") {
                                    bridge.launchIndex(index);
                                    rootWindow.dismissLauncher();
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
