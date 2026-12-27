// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ApplicationWindow {
    id: rootWindow
    visible: true
    width: 1000
    height: 680
    minimumWidth: 640
    minimumHeight: 440
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: (typeof bridge !== "undefined" ? bridge.fileName : "Tinexus Photos")

    readonly property bool isDark: (typeof bridge === "undefined" || bridge.darkMode)
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accent: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color pillBg: {
        const c = Qt.color(pal.bgCard)
        return Qt.rgba(c.r, c.g, c.b, 0.88)
    }
    readonly property color arrowBg: {
        const c = Qt.color(pal.bgCard)
        return Qt.rgba(c.r, c.g, c.b, 0.84)
    }
    readonly property string iconTint: encodeURIComponent(pal.textPrimary)
    readonly property bool hasValidImage: typeof bridge !== "undefined" && bridge.currentPath !== "" && bridge.imageValid && photoImg.status !== Image.Error
    property real zoomFactor: 1.0
    property real panX: 0.0
    property real panY: 0.0
    property bool infoVisible: true
    property bool trashConfirmOpen: false
    property bool isFullscreen: false
    property bool fileChooserOpen: false
    readonly property bool hasQmlChooser: (typeof chooserBridge !== "undefined" && chooserBridge && typeof tinexusChooserQmlUrl !== "undefined" && String(tinexusChooserQmlUrl).length > 0)

    function toggleFullscreen() {
        isFullscreen = !isFullscreen
        if (isFullscreen) rootWindow.showFullScreen()
        else rootWindow.showNormal()
    }

    function fitToWindow() {
        resetView()
    }

    function actualSize() {
        if (typeof bridge === "undefined" || bridge.imageWidth <= 0 || bridge.imageHeight <= 0) {
            resetView()
            return
        }
        const fitW = Math.max(1, stage.width - 36)
        const fitH = Math.max(1, stage.height - 36)
        const fitScale = Math.min(fitW / bridge.imageWidth, fitH / bridge.imageHeight)
        if (fitScale > 0) {
            zoomFactor = Math.max(0.15, Math.min(8.0, 1.0 / fitScale))
            panX = 0.0
            panY = 0.0
        }
    }

    function zoomAt(mult, anchorX, anchorY) {
        const oldZ = zoomFactor
        const nextZ = Math.max(0.15, Math.min(8.0, oldZ * mult))
        if (Math.abs(nextZ - oldZ) < 0.0001) return
        const ratio = nextZ / oldZ
        const dx = anchorX - stage.width * 0.5
        const dy = anchorY - stage.height * 0.5
        panX = dx - (dx - panX) * ratio
        panY = dy - (dy - panY) * ratio
        zoomFactor = nextZ
        clampPan()
    }

    function clampPan() {
        if (zoomFactor <= 1.01) {
            panX = 0.0
            panY = 0.0
            return
        }
        const maxX = Math.max(0, (stage.width * zoomFactor - stage.width) * 0.5)
        const maxY = Math.max(0, (stage.height * zoomFactor - stage.height) * 0.5)
        panX = Math.max(-maxX, Math.min(maxX, panX))
        panY = Math.max(-maxY, Math.min(maxY, panY))
    }

    function resetView() {
        zoomFactor = 1.0
        panX = 0.0
        panY = 0.0
    }

    function zoomBy(mult) {
        const next = Math.max(0.15, Math.min(8.0, zoomFactor * mult))
        zoomFactor = next
        clampPan()
    }

    Connections {
        target: (typeof bridge !== "undefined" && bridge) ? bridge : null
        function onImageChanged() {
            rootWindow.resetView()
        }
        function onShowOpenChooserRequested(startDir) {
            if (photosChooserLoader.status === Loader.Error || !rootWindow.hasQmlChooser) {
                bridge.openFileWithFallback()
                return
            }
            chooserBridge.configureOpen(
                "Open Image",
                startDir,
                "Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg *.gif);;All Files (*)",
                false)
            rootWindow.fileChooserOpen = true
        }
    }

    Connections {
        target: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge : null
        function onAccepted(paths) {
            if (!rootWindow.fileChooserOpen) return
            rootWindow.fileChooserOpen = false
            if (paths && paths.length > 0 && typeof bridge !== "undefined") {
                bridge.openImage(paths[0])
            }
        }
        function onCancelled() {
            rootWindow.fileChooserOpen = false
        }
    }

    Component.onCompleted: {
        if (typeof bridge !== "undefined" && rootWindow.hasQmlChooser) {
            bridge.enableQmlChooser(true)
        }
    }

    Shortcut { sequence: "Left";  enabled: !rootWindow.trashConfirmOpen; onActivated: if (typeof bridge !== "undefined") bridge.prevImage() }
    Shortcut { sequence: "Right"; enabled: !rootWindow.trashConfirmOpen; onActivated: if (typeof bridge !== "undefined") bridge.nextImage() }
    Shortcut { sequence: "Ctrl+O"; enabled: !rootWindow.trashConfirmOpen; onActivated: if (typeof bridge !== "undefined") bridge.openFileDialog() }
    Shortcut { sequence: "Ctrl+C"; enabled: !rootWindow.trashConfirmOpen; onActivated: if (typeof bridge !== "undefined") bridge.copyImageToClipboard() }
    Shortcut { sequence: "Ctrl+="; enabled: !rootWindow.trashConfirmOpen; onActivated: rootWindow.zoomBy(1.2) }
    Shortcut { sequence: "Ctrl+-"; enabled: !rootWindow.trashConfirmOpen; onActivated: rootWindow.zoomBy(1.0 / 1.2) }
    Shortcut { sequence: "Ctrl+0"; enabled: !rootWindow.trashConfirmOpen; onActivated: rootWindow.fitToWindow() }
    Shortcut { sequence: "Ctrl+1"; enabled: !rootWindow.trashConfirmOpen; onActivated: rootWindow.actualSize() }
    Shortcut { sequence: "L"; enabled: !rootWindow.trashConfirmOpen; onActivated: if (typeof bridge !== "undefined") bridge.rotateLeft() }
    Shortcut { sequence: "R"; enabled: !rootWindow.trashConfirmOpen; onActivated: if (typeof bridge !== "undefined") bridge.rotateRight() }
    Shortcut { sequence: "I"; enabled: !rootWindow.trashConfirmOpen; onActivated: rootWindow.infoVisible = !rootWindow.infoVisible }
    Shortcut { sequence: "F11"; enabled: !rootWindow.trashConfirmOpen; onActivated: rootWindow.toggleFullscreen() }
    Shortcut { sequence: "Escape"; enabled: rootWindow.isFullscreen && !rootWindow.trashConfirmOpen; onActivated: rootWindow.toggleFullscreen() }
    Shortcut {
        sequence: "Delete"
        enabled: !rootWindow.trashConfirmOpen && typeof bridge !== "undefined" && bridge.currentPath !== ""
        onActivated: rootWindow.trashConfirmOpen = true
    }

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
        fillColor: rootWindow.pal.bgCanvas
        borderColor: rootWindow.pal.borderHairline
        borderWidth: isSharp ? 0 : 1

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ── Top Toolbar ───────────────────────────────────────────────
            Rectangle {
                visible: !rootWindow.isFullscreen
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                color: rootWindow.pal.ssdTitleBg

                MouseArea {
                    anchors.fill: parent
                    onPressed: rootWindow.startSystemMove()
                    onDoubleClicked: {
                        if (rootWindow.visibility === Window.Maximized) rootWindow.showNormal()
                        else rootWindow.showMaximized()
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 10

                    Text {
                        textFormat: Text.PlainText
                        text: typeof bridge !== "undefined" ? bridge.fileName : "Tinexus Photos"
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: 260
                    }

                    Item { Layout.fillWidth: true }

                    // Viewer Action Controls (static delegates; zoom label binds directly)
                    Row {
                        spacing: 6

                        Repeater {
                            model: [
                                { label: "Open",   icon: "document-open",       act: "open" },
                                { label: "Fit",    icon: "",                    act: "fit" },
                                { label: "1:1",    icon: "",                    act: "actual" },
                                { label: "-",      icon: "",                    act: "zoomout" },
                                { label: "100%",   icon: "",                    act: "reset" },
                                { label: "+",      icon: "",                    act: "zoomin" },
                                { label: "Rotate", icon: "object-rotate-right", act: "rotateR" },
                                { label: "Copy",   icon: "",                    act: "copy" },
                                { label: "Trash",  icon: "",                    act: "trash" },
                                { label: "Full",   icon: "",                    act: "fullscreen" },
                                { label: "About",  icon: "",                    act: "about" }
                            ]
                            delegate: Rectangle {
                                readonly property bool isActionDisabled:
                                    (modelData.act === "rotateR" || modelData.act === "copy" || modelData.act === "actual") && !rootWindow.hasValidImage ||
                                    (modelData.act === "trash" && (typeof bridge === "undefined" || bridge.currentPath === ""))
                                height: 28
                                width: actRow.implicitWidth + 14
                                radius: 7
                                opacity: isActionDisabled ? 0.45 : 1.0
                                color: actMouse.pressed && !isActionDisabled
                                       ? rootWindow.pal.pressedFill
                                       : (actMouse.containsMouse && !isActionDisabled ? rootWindow.pal.hoverFill : "transparent")
                                border.color: rootWindow.pal.borderHairline
                                border.width: 1

                                Row {
                                    id: actRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Image {
                                        visible: modelData.icon !== ""
                                        width: 14; height: 14
                                        anchors.verticalCenter: parent.verticalCenter
                                        source: modelData.icon ? ("image://tinexus/" + modelData.icon + "?color=" + rootWindow.iconTint) : ""
                                        sourceSize: Qt.size(Math.round(14 * Screen.devicePixelRatio), Math.round(14 * Screen.devicePixelRatio))
                                    }
                                    Text {
                                        textFormat: Text.PlainText
                                        text: modelData.act === "reset" ? (Math.round(rootWindow.zoomFactor * 100) + "%") : modelData.label
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: modelData.act === "trash" ? rootWindow.pal.error : rootWindow.pal.textPrimary
                                        font.pixelSize: 12
                                    }
                                }

                                MouseArea {
                                    id: actMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: !parent.isActionDisabled
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.act === "about") { photosAboutWin.present(); return }
                                        if (modelData.act === "fullscreen") { rootWindow.toggleFullscreen(); return }
                                        if (typeof bridge === "undefined") return
                                        if (modelData.act === "open") bridge.openFileDialog()
                                        else if (modelData.act === "fit") rootWindow.fitToWindow()
                                        else if (modelData.act === "actual") rootWindow.actualSize()
                                        else if (modelData.act === "zoomout") rootWindow.zoomBy(1.0 / 1.2)
                                        else if (modelData.act === "reset") rootWindow.resetView()
                                        else if (modelData.act === "zoomin") rootWindow.zoomBy(1.2)
                                        else if (modelData.act === "rotateR") bridge.rotateRight()
                                        else if (modelData.act === "copy") bridge.copyImageToClipboard()
                                        else if (modelData.act === "trash") rootWindow.trashConfirmOpen = true
                                    }
                                }
                            }
                        }

                        // Primary Set as Wallpaper CTA
                        Rectangle {
                            height: 28
                            width: wallBtnText.implicitWidth + 22
                            radius: 7
                            visible: typeof bridge !== "undefined" && bridge.currentPath !== ""
                            enabled: rootWindow.hasValidImage
                            color: rootWindow.accent
                            opacity: !enabled ? 0.45 : (wallMouse.pressed ? 0.80 : (wallMouse.containsMouse ? 0.90 : 1.0))

                            Text {
                                id: wallBtnText
                                anchors.centerIn: parent
                                text: "Set as Wallpaper"
                                color: rootWindow.accentBtnText
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: wallMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (typeof bridge !== "undefined") bridge.setAsWallpaper()
                            }
                        }
                    }

                    WindowControls {
                        targetWindow: rootWindow
                        isDark: rootWindow.isDark
                        accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                        Layout.leftMargin: 4
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 1
                color: rootWindow.pal.borderHairline
            }

            // ── Interactive Image Canvas ──────────────────────────────────
            Item {
                id: stage
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                // Empty State
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    visible: typeof bridge === "undefined" || bridge.currentPath === ""

                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 56; height: 56
                        source: "image://tinexus/image-x-generic"
                        sourceSize: Qt.size(56, 56)
                        opacity: 0.75
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "No image open"
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 15
                        font.weight: Font.Medium
                    }

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: openEmptyText.implicitWidth + 28
                        height: 34
                        radius: 8
                        color: rootWindow.accent

                        Text {
                            id: openEmptyText
                            anchors.centerIn: parent
                            text: "Open Image (Ctrl+O)"
                            color: rootWindow.accentBtnText
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.openFileDialog()
                        }
                    }
                }

                // Image Viewport (Pan + Wheel Zoom + Pinch Zoom + Rotate)
                Item {
                    anchors.fill: parent
                    visible: typeof bridge !== "undefined" && bridge.currentPath !== ""

                    readonly property bool showAnimated: typeof bridge !== "undefined" && bridge.isAnimated && bridge.imageValid
                    readonly property int maxDecodeDim: Math.min(4096, Math.round(Math.max(stage.width, stage.height) * Screen.devicePixelRatio * 2))

                    Image {
                        id: photoImg
                        visible: !parent.showAnimated && (typeof bridge !== "undefined" && bridge.imageValid) && status !== Image.Error
                        readonly property bool quarterTurn: typeof bridge !== "undefined" && (Math.abs(Math.round(bridge.rotationAngle / 90)) % 2 === 1)
                        width: Math.max(1, (quarterTurn ? stage.height : stage.width) - 36)
                        height: Math.max(1, (quarterTurn ? stage.width : stage.height) - 36)
                        x: (stage.width - width) / 2 + rootWindow.panX
                        y: (stage.height - height) / 2 + rootWindow.panY
                        source: (typeof bridge !== "undefined" && bridge.imageValid && !parent.showAnimated) ? bridge.currentImageUrl : ""
                        sourceSize: Qt.size(parent.maxDecodeDim, parent.maxDecodeDim)
                        fillMode: Image.PreserveAspectFit
                        autoTransform: true
                        asynchronous: true
                        smooth: true
                        mipmap: false
                        scale: rootWindow.zoomFactor
                        rotation: typeof bridge !== "undefined" ? bridge.rotationAngle : 0

                        Behavior on width { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Behavior on height { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Behavior on rotation { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                    }

                    AnimatedImage {
                        id: animPhotoImg
                        visible: parent.showAnimated
                        playing: visible
                        readonly property bool quarterTurn: typeof bridge !== "undefined" && (Math.abs(Math.round(bridge.rotationAngle / 90)) % 2 === 1)
                        width: Math.max(1, (quarterTurn ? stage.height : stage.width) - 36)
                        height: Math.max(1, (quarterTurn ? stage.width : stage.height) - 36)
                        x: (stage.width - width) / 2 + rootWindow.panX
                        y: (stage.height - height) / 2 + rootWindow.panY
                        source: (typeof bridge !== "undefined" && parent.showAnimated) ? bridge.currentImageUrl : ""
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        smooth: true
                        scale: rootWindow.zoomFactor
                        rotation: typeof bridge !== "undefined" ? bridge.rotationAngle : 0
                    }

                    // Loading Indicator
                    BusyIndicator {
                        anchors.centerIn: parent
                        running: !parent.showAnimated && photoImg.status === Image.Loading
                        visible: running
                    }

                    // Error Overlay (corrupt, unreadable, or oversized image)
                    Column {
                        anchors.centerIn: parent
                        spacing: 10
                        visible: typeof bridge !== "undefined" && (!bridge.imageValid || photoImg.status === Image.Error)

                        Image {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 48; height: 48
                            source: "image://tinexus/dialog-warning?color=" + encodeURIComponent(rootWindow.pal.warning)
                            sourceSize: Qt.size(Math.round(48 * Screen.devicePixelRatio), Math.round(48 * Screen.devicePixelRatio))
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            textFormat: Text.PlainText
                            text: (typeof bridge !== "undefined" && bridge.imageError.length > 0)
                                  ? bridge.imageError
                                  : "Unable to display this image."
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 14
                            font.weight: Font.Medium
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            textFormat: Text.PlainText
                            text: typeof bridge !== "undefined" ? bridge.fileName : ""
                            color: rootWindow.pal.textSecondary
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                            width: Math.min(implicitWidth, stage.width - 64)
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }

                    PinchHandler {
                        target: null
                        onScaleChanged: function(delta) {
                            rootWindow.zoomBy(delta)
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        property real lastX: 0
                        property real lastY: 0
                        property bool dragging: false
                        cursorShape: rootWindow.zoomFactor > 1.01
                                     ? (dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                                     : Qt.ArrowCursor

                        onPressed: function(mouse) {
                            lastX = mouse.x
                            lastY = mouse.y
                            dragging = true
                        }
                        onPositionChanged: function(mouse) {
                            if (dragging && rootWindow.zoomFactor > 1.01) {
                                rootWindow.panX += (mouse.x - lastX)
                                rootWindow.panY += (mouse.y - lastY)
                                rootWindow.clampPan()
                                lastX = mouse.x
                                lastY = mouse.y
                            }
                        }
                        onReleased: dragging = false
                        onCanceled: dragging = false
                        onDoubleClicked: {
                            if (Math.abs(rootWindow.zoomFactor - 1.0) < 0.05) {
                                rootWindow.zoomBy(2.0)
                            } else {
                                rootWindow.resetView()
                            }
                        }
                        onWheel: function(wheel) {
                            const dy = wheel.angleDelta.y
                            if (dy !== 0) {
                                rootWindow.zoomAt(Math.pow(1.15, dy / 120.0), wheel.x, wheel.y)
                            }
                        }
                    }

                    // Left / Right Folder Navigation Arrows
                    Rectangle {
                        anchors.left: parent.left; anchors.leftMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 40; radius: 20
                        visible: typeof bridge !== "undefined" && bridge.canGoPrev
                        color: prevArea.containsMouse ? rootWindow.pal.bgCard : rootWindow.arrowBg
                        border.color: rootWindow.pal.borderHairline; border.width: 1

                        Text { anchors.centerIn: parent; text: "‹"; color: rootWindow.pal.textPrimary; font.pixelSize: 22 }
                        MouseArea {
                            id: prevArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.prevImage()
                        }
                    }

                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 40; radius: 20
                        visible: typeof bridge !== "undefined" && bridge.canGoNext
                        color: nextArea.containsMouse ? rootWindow.pal.bgCard : rootWindow.arrowBg
                        border.color: rootWindow.pal.borderHairline; border.width: 1

                        Text { anchors.centerIn: parent; text: "›"; color: rootWindow.pal.textPrimary; font.pixelSize: 22 }
                        MouseArea {
                            id: nextArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.nextImage()
                        }
                    }

                    // Floating Image Dimensions / Metadata Info Pill
                    Rectangle {
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                        anchors.horizontalCenter: parent.horizontalCenter
                        height: 30
                        width: infoRow.implicitWidth + 24
                        radius: 15
                        visible: rootWindow.infoVisible && typeof bridge !== "undefined" && bridge.currentPath !== ""
                        color: rootWindow.pillBg
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1

                        Row {
                            id: infoRow
                            anchors.centerIn: parent
                            spacing: 12

                            Text {
                                textFormat: Text.PlainText
                                text: (typeof bridge !== "undefined" && bridge.imageWidth > 0 && bridge.imageHeight > 0)
                                      ? (bridge.imageWidth + " × " + bridge.imageHeight)
                                      : "Unknown"
                                color: rootWindow.pal.textPrimary
                                font.pixelSize: 11
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: typeof bridge !== "undefined" ? bridge.formatStr : ""
                                color: rootWindow.pal.textSecondary
                                font.pixelSize: 11
                                visible: text.length > 0
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: typeof bridge !== "undefined" ? bridge.fileSizeStr : ""
                                color: rootWindow.pal.textSecondary
                                font.pixelSize: 11
                                visible: text.length > 0
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: typeof bridge !== "undefined" ? ((bridge.currentIndex + 1) + " / " + bridge.folderCount) : ""
                                color: rootWindow.pal.textSecondary
                                font.pixelSize: 11
                                visible: typeof bridge !== "undefined" && bridge.folderCount > 0
                            }
                        }
                    }
                }

                // Always-visible Status / Error Toast (independent of info pill or empty state)
                Rectangle {
                    anchors.top: parent.top; anchors.topMargin: 14
                    anchors.horizontalCenter: parent.horizontalCenter
                    z: 20
                    height: 30
                    width: toastText.implicitWidth + 24
                    radius: 15
                    visible: typeof bridge !== "undefined" && bridge.statusMessage.length > 0 && !(!bridge.imageValid && bridge.currentPath !== "")
                    color: rootWindow.pillBg
                    border.color: (typeof bridge !== "undefined" && bridge.statusIsError) ? rootWindow.pal.error : rootWindow.pal.borderHairline
                    border.width: 1

                    Text {
                        id: toastText
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: typeof bridge !== "undefined" ? bridge.statusMessage : ""
                        color: (typeof bridge !== "undefined" && bridge.statusIsError) ? rootWindow.pal.error : rootWindow.accent
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }
                }
            }
        }

        // ── Move to Trash Confirmation Modal ──────────────────────────
        BaseModal {
            id: trashConfirmModal
            open: rootWindow.trashConfirmOpen
            z: 200
            scrimOpacity: 0.45
            cardWidth: 380
            cardHeight: 152
            cardRadius: 12
            onCloseRequested: rootWindow.trashConfirmOpen = false

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: "Move \"" + (typeof bridge !== "undefined" ? bridge.fileName : "image") + "\" to Trash?"
                    color: rootWindow.pal.textPrimary
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideMiddle
                }

                Text {
                    Layout.fillWidth: true
                    text: "You can restore this photo later from Trash in Tinexus Files."
                    color: rootWindow.pal.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                Item { Layout.fillHeight: true }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        height: 30; width: 76; radius: 7
                        color: rootWindow.pal.hoverFill
                        border.color: rootWindow.pal.borderHairline; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: rootWindow.pal.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.trashConfirmOpen = false }
                    }
                    Rectangle {
                        height: 30; width: 118; radius: 7
                        color: rootWindow.pal.error
                        Text { anchors.centerIn: parent; text: "Move to Trash"; color: "#FFFFFF"; font.pixelSize: 12; font.weight: Font.DemiBold }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                rootWindow.trashConfirmOpen = false
                                if (typeof bridge !== "undefined") bridge.moveCurrentToTrash()
                            }
                        }
                    }
                }
            }
        }

        // ── Drag-and-Drop Image Open ──────────────────────────────────
        DropArea {
            anchors.fill: parent
            z: 10
            onDropped: function(drop) {
                if (typeof bridge === "undefined" || !drop.hasUrls) return
                for (let i = 0; i < drop.urls.length; ++i) {
                    const u = String(drop.urls[i])
                    if (u.startsWith("file://")) {
                        bridge.openImage(decodeURIComponent(u.slice(7)))
                        break
                    }
                }
                drop.acceptProposedAction()
            }
        }

        // ── Shared Tinexus File Chooser Modal (with QFileDialog fallback) ──
        BaseModal {
            id: photosFileChooserModal
            open: rootWindow.fileChooserOpen
            z: 220
            scrimOpacity: 0.50
            cardWidth: Math.min(rootWindow.width - 48, 860)
            cardHeight: Math.min(rootWindow.height - 48, 540)
            cardRadius: 12
            clipContent: true
            onCloseRequested: {
                rootWindow.fileChooserOpen = false
                if (typeof chooserBridge !== "undefined" && chooserBridge) chooserBridge.cancel()
            }

            Loader {
                id: photosChooserLoader
                anchors.fill: parent
                active: rootWindow.hasQmlChooser
                source: rootWindow.hasQmlChooser ? tinexusChooserQmlUrl : ""
                onLoaded: {
                    if (item) {
                        item.fcBridge = chooserBridge
                        item.isDark = Qt.binding(function() { return rootWindow.isDark })
                        item.accentIndex = Qt.binding(function() { return (typeof bridge !== "undefined") ? bridge.accentIndex : 0 })
                    }
                }
                onStatusChanged: {
                    if (status === Loader.Error && typeof bridge !== "undefined") {
                        rootWindow.fileChooserOpen = false
                        bridge.openFileWithFallback()
                    }
                }
            }
        }

        WindowResizeEdges {
            targetWindow: rootWindow
        }
    }

    TinexusAboutWindow {
        id: photosAboutWin
        appWin: rootWindow
        appName: "Tinexus Photos"
        appIcon: "tinexus-photos"
        appVersion: (typeof bridge !== "undefined" && bridge) ? bridge.appVersion : "0.1.0"
        appDescription: "Simple, fast image viewer for Tinexus OS."
        appLicense: "GPL-2.0-or-later"
        isDark: rootWindow.isDark
        accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
        whatsNewGroups: (typeof bridge !== "undefined" && bridge && bridge.whatsNewEntries) ? bridge.whatsNewEntries : []
    }
}
