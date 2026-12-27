// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

// In-app Tinexus-styled image file browser replacing the legacy QtWidgets QFileDialog.
BaseModal {
    id: root
    readonly property bool isOpen: (typeof bridge !== "undefined") ? bridge.wallpaperPickerOpen : false
    readonly property bool hasSharedChooser: (typeof chooserBridge !== "undefined" && chooserBridge && typeof tinexusChooserQmlUrl !== "undefined" && String(tinexusChooserQmlUrl).length > 0 && sharedChooserLoader.status !== Loader.Error)

    function fileUrlFromPath(p) {
        if (!p || String(p).length === 0) return ""
        const s = String(p)
        if (s.indexOf("file://") === 0) return s
        return "file://" + s.split("/").map(encodeURIComponent).join("/")
    }

    property string selectedPath: ""
    property string selectedName: ""
    property bool selectedBroken: false
    property bool selectedReady: false

    open: isOpen && !hasSharedChooser
    closeOnBackdropClick: false
    z: 205
    scrimOpacity: 0.48
    cardWidth: Math.min(width - 48, 640)
    cardHeight: Math.min(height - 48, 430)
    cardRadius: 12
    clipContent: true
    onCloseRequested: if (typeof bridge !== "undefined") bridge.closeWallpaperPicker()

    onIsOpenChanged: {
        if (!isOpen) {
            selectedPath = ""
            selectedName = ""
            selectedBroken = false
            selectedReady = false
        } else if (hasSharedChooser && typeof chooserBridge !== "undefined" && chooserBridge) {
            const startDir = (typeof bridge !== "undefined" && bridge.pickerCurrentDir) ? bridge.pickerCurrentDir : ""
            chooserBridge.configureOpen(
                "Choose Wallpaper",
                startDir,
                "Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg);;All Files (*)",
                false)
            chooserBridge.viewMode = "grid"
        }
    }

    Connections {
        target: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge : null
        function onAccepted(paths) {
            if (!root.isOpen) return
            if (paths && paths.length > 0 && typeof bridge !== "undefined") {
                bridge.selectPickerFile(paths[0])
            }
        }
        function onCancelled() {
            if (root.isOpen && typeof bridge !== "undefined") {
                bridge.closeWallpaperPicker()
            }
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onWallpaperPickerChanged() {
            selectedPath = ""
            selectedName = ""
            selectedBroken = false
            selectedReady = false
        }
    }

    // Shared separate modal PortalChooserWindow (falls back to legacy layout below if load fails)
    Loader {
        id: sharedChooserLoader
        active: typeof chooserBridge !== "undefined" && chooserBridge && typeof tinexusChooserQmlUrl !== "undefined" && String(tinexusChooserQmlUrl).length > 0
        source: active ? tinexusChooserQmlUrl : ""
        onLoaded: {
            if (item) {
                item.ownerWindow = Qt.binding(function() { return root.Window.window })
                item.fcBridge = chooserBridge
                item.modalEnabled = true
                item.isDark = Qt.binding(function() { return typeof bridge !== "undefined" ? bridge.darkMode : true })
                item.accentIndex = Qt.binding(function() { return typeof bridge !== "undefined" ? bridge.accentIndex : 0 })
                item.visible = Qt.binding(function() { return root.isOpen && root.hasSharedChooser })
            }
        }
    }

    ColumnLayout {
        visible: !root.hasSharedChooser || sharedChooserLoader.status !== Loader.Ready
        anchors.fill: parent
        spacing: 0

            // ── Top Toolbar (matching Tinexus Files header) ─────────────
            Rectangle {
                Layout.fillWidth: true
                height: 44
                color: root.pal.bgSidebar

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Rectangle {
                        width: 26
                        height: 26
                        radius: 6
                        color: upArea.pressed ? root.pal.pressedFill : (upArea.containsMouse ? root.pal.hoverFill : root.pal.bgCard)
                        border.color: root.pal.borderHairline
                        border.width: 1
                        opacity: (typeof bridge !== "undefined" && bridge.pickerCanGoUp) ? 1.0 : 0.4

                        Image {
                            anchors.centerIn: parent
                            width: 12
                            height: 12
                            sourceSize: Qt.size(12, 12)
                            source: "image://tinexus/go-previous-symbolic?color=" + encodeURIComponent(root.pal.textPrimary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: upArea
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: typeof bridge !== "undefined" && bridge.pickerCanGoUp
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.goPickerUp()
                        }
                    }

                    Text {
                        text: "Choose Wallpaper"
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(13)
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 26
                        radius: 6
                        color: root.pal.inputBg
                        border.color: root.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: Text.AlignVCenter
                            text: (typeof bridge !== "undefined") ? bridge.pickerCurrentDir : ""
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            elide: Text.ElideMiddle
                        }
                    }

                    // Tinexus signature Warm Red circle -> crisp × close button matching WindowControls
                    Item {
                        width: 22
                        height: 22

                        Canvas {
                            id: closeCanvas
                            anchors.centerIn: parent
                            width: 20
                            height: 20
                            readonly property color closeWarmRed: root.darkMode ? "#F87171" : "#DC2626"
                            property real morph: closeArea.containsMouse ? 1.0 : 0.0
                            property color fillCol: closeArea.pressed ? Qt.darker(closeWarmRed, 1.15) : closeWarmRed
                            Behavior on morph { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                            onMorphChanged: requestPaint()
                            onFillColChanged: requestPaint()
                            Component.onCompleted: requestPaint()

                            scale: closeArea.pressed ? 0.92 : 1.0
                            Behavior on scale { NumberAnimation { duration: 90 } }

                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)

                                var t = morph
                                var cx = width * 0.5
                                var cy = height * 0.5
                                var col = fillCol

                                var circleFade = Math.max(0.0, 1.0 - t * 1.35)
                                if (circleFade > 0.01) {
                                    var rad = 6.5 * (1.0 - 0.35 * t)
                                    ctx.save()
                                    ctx.globalAlpha = circleFade
                                    ctx.fillStyle = col.toString()
                                    ctx.beginPath()
                                    ctx.arc(cx, cy, rad, 0, Math.PI * 2)
                                    ctx.closePath()
                                    ctx.fill()
                                    ctx.restore()
                                }

                                var crossProg = Math.min(1.0, Math.max(0.0, (t - 0.12) / 0.88))
                                if (crossProg > 0.01) {
                                    var arm = 4.4 * crossProg
                                    ctx.save()
                                    ctx.globalAlpha = crossProg
                                    ctx.strokeStyle = col.toString()
                                    ctx.lineWidth = 1.8
                                    ctx.lineCap = "round"
                                    ctx.beginPath()
                                    ctx.moveTo(cx - arm, cy - arm)
                                    ctx.lineTo(cx + arm, cy + arm)
                                    ctx.moveTo(cx + arm, cy - arm)
                                    ctx.lineTo(cx - arm, cy + arm)
                                    ctx.stroke()
                                    ctx.restore()
                                }
                            }
                        }

                        MouseArea {
                            id: closeArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.closeWallpaperPicker()
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: root.pal.borderHairline
                }
            }

            // ── Main Split View: Places Sidebar + Thumbnail Browser ────
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Left Places Pane
                Rectangle {
                    Layout.fillHeight: true
                    Layout.preferredWidth: 144
                    color: root.pal.bgSidebar

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 3

                        Text {
                            text: "Places"
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            font.weight: Font.DemiBold
                            Layout.leftMargin: 6
                            Layout.bottomMargin: 2
                        }

                        Repeater {
                            model: (typeof bridge !== "undefined") ? bridge.pickerPlaces : []

                            delegate: Rectangle {
                                readonly property bool isCur: (typeof bridge !== "undefined") && bridge.pickerCurrentDir === modelData.path
                                Layout.fillWidth: true
                                height: 30
                                radius: 7
                                color: isCur
                                       ? root.acc.selected_tint
                                       : (placeArea.containsMouse ? root.pal.hoverFill : "transparent")
                                border.color: isCur ? root.acc.primary : "transparent"
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Image {
                                        width: 16
                                        height: 16
                                        sourceSize: Qt.size(16, 16)
                                        source: "image://tinexus/" + modelData.icon
                                        fillMode: Image.PreserveAspectFit
                                    }

                                    Text {
                                        text: modelData.label
                                        color: isCur ? root.acc.primary : root.pal.textPrimary
                                        font.pixelSize: Theme.sp(12)
                                        font.weight: isCur ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }

                                MouseArea {
                                    id: placeArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (typeof bridge !== "undefined") bridge.openPickerDir(modelData.path)
                                }
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 1
                        color: root.pal.borderHairline
                    }
                }

                // Right Folder & Image Grid
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: root.pal.bgCanvas

                    GridView {
                        id: fileGrid
                        anchors.fill: parent
                        anchors.margins: 10
                        clip: true
                        cellWidth: Math.max(108, Math.floor(width / Math.max(2, Math.floor(width / 118))))
                        cellHeight: 112
                        boundsBehavior: Flickable.StopAtBounds
                        model: (typeof bridge !== "undefined") ? bridge.pickerEntries : []

                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Item {
                            width: fileGrid.cellWidth
                            height: fileGrid.cellHeight

                            readonly property bool isDir: modelData.isDir === true
                            readonly property bool isSel: !isDir && root.selectedPath === modelData.path

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 4
                                radius: 8
                                color: isSel
                                       ? root.acc.selected_tint
                                       : (entryArea.containsMouse ? root.pal.hoverFill : root.pal.bgCard)
                                border.color: isSel ? root.acc.primary : root.pal.borderHairline
                                border.width: isSel ? 2 : 1

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    spacing: 5

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        Image {
                                            visible: isDir
                                            anchors.centerIn: parent
                                            width: 40
                                            height: 40
                                            sourceSize: Qt.size(40, 40)
                                            source: "image://tinexus/folder"
                                            fillMode: Image.PreserveAspectFit
                                        }

                                        Rectangle {
                                            visible: !isDir
                                            anchors.fill: parent
                                            radius: 5
                                            color: root.pal.bgSidebar
                                            clip: true

                                            Image {
                                                id: pickerThumb
                                                anchors.fill: parent
                                                source: !isDir ? root.fileUrlFromPath(modelData.path) : ""
                                                sourceSize.width: 140
                                                sourceSize.height: 88
                                                fillMode: Image.PreserveAspectCrop
                                                asynchronous: true
                                                cache: true
                                                visible: status !== Image.Error
                                                onStatusChanged: {
                                                    if (isSel && !isDir) {
                                                        root.selectedBroken = (status === Image.Error)
                                                        root.selectedReady = (status === Image.Ready)
                                                    }
                                                }
                                            }

                                            Rectangle {
                                                anchors.fill: parent
                                                visible: !isDir && pickerThumb.status === Image.Error
                                                color: root.darkMode ? "#2A1B1E" : "#FBEAEA"

                                                Column {
                                                    anchors.centerIn: parent
                                                    spacing: 2
                                                    Text {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: "!"
                                                        color: root.pal.error
                                                        font.pixelSize: Theme.sp(16)
                                                        font.weight: Font.Bold
                                                    }
                                                    Text {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: "Unreadable"
                                                        color: root.pal.error
                                                        font.pixelSize: Theme.sp(9)
                                                        font.weight: Font.Medium
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: modelData.name
                                        textFormat: Text.PlainText
                                        color: (!isDir && pickerThumb.status === Image.Error) ? root.pal.error : root.pal.textPrimary
                                        font.pixelSize: Theme.sp(11)
                                        font.weight: isSel ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideMiddle
                                    }
                                }

                                MouseArea {
                                    id: entryArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (isDir) {
                                            if (typeof bridge !== "undefined") bridge.openPickerDir(modelData.path)
                                        } else {
                                            root.selectedPath = modelData.path
                                            root.selectedName = modelData.name
                                            root.selectedBroken = (pickerThumb.status === Image.Error)
                                            root.selectedReady = (pickerThumb.status === Image.Ready)
                                        }
                                    }
                                    onDoubleClicked: {
                                        if (!isDir && pickerThumb.status === Image.Ready && typeof bridge !== "undefined") {
                                            bridge.selectPickerFile(modelData.path)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: fileGrid.count === 0
                        text: "No images or folders here"
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                    }
                }
            }

            // ── Bottom Action Footer ────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 46
                color: root.pal.bgSidebar

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: root.pal.borderHairline
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        text: root.selectedBroken
                              ? ("Cannot decode: " + root.selectedName)
                              : (root.selectedName.length > 0
                                 ? root.selectedName
                                 : "Select an image (PNG, JPG, WebP, BMP)")
                        textFormat: Text.PlainText
                        color: root.selectedBroken
                               ? root.pal.error
                               : (root.selectedName.length > 0 ? root.pal.textPrimary : root.pal.textSecondary)
                        font.pixelSize: Theme.sp(11)
                        elide: Text.ElideMiddle
                    }

                    TinexusButton {
                        text: "Cancel"
                        onClicked: if (typeof bridge !== "undefined") bridge.closeWallpaperPicker()
                    }

                    TinexusButton {
                        text: "Set Wallpaper"
                        primary: true
                        enabled: root.selectedPath.length > 0 && root.selectedReady && !root.selectedBroken
                        opacity: enabled ? 1.0 : 0.45
                        onClicked: {
                            if (typeof bridge !== "undefined" && root.selectedPath.length > 0 && root.selectedReady && !root.selectedBroken) {
                                bridge.selectPickerFile(root.selectedPath)
                            }
                        }
                    }
                }
            }
        }
    }
