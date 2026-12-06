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
    property real zoomFactor: 1.0
    property real panX: 0.0
    property real panY: 0.0
    property bool infoVisible: true

    function resetView() {
        zoomFactor = 1.0
        panX = 0.0
        panY = 0.0
    }

    function zoomBy(mult) {
        var next = Math.max(0.15, Math.min(8.0, zoomFactor * mult))
        zoomFactor = next
        if (zoomFactor <= 1.01) {
            panX = 0.0
            panY = 0.0
        }
    }

    Connections {
        target: bridge
        function onImageChanged() {
            rootWindow.resetView()
        }
    }

    Shortcut { sequence: "Left";  onActivated: if (typeof bridge !== "undefined") bridge.prevImage() }
    Shortcut { sequence: "Right"; onActivated: if (typeof bridge !== "undefined") bridge.nextImage() }
    Shortcut { sequence: "Ctrl+O"; onActivated: if (typeof bridge !== "undefined") bridge.openFileDialog() }
    Shortcut { sequence: "Ctrl+="; onActivated: rootWindow.zoomBy(1.2) }
    Shortcut { sequence: "Ctrl+-"; onActivated: rootWindow.zoomBy(1.0 / 1.2) }
    Shortcut { sequence: "Ctrl+0"; onActivated: rootWindow.resetView() }
    Shortcut { sequence: "L"; onActivated: if (typeof bridge !== "undefined") bridge.rotateLeft() }
    Shortcut { sequence: "R"; onActivated: if (typeof bridge !== "undefined") bridge.rotateRight() }
    Shortcut { sequence: "I"; onActivated: rootWindow.infoVisible = !rootWindow.infoVisible }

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
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                color: rootWindow.isDark ? "#22211E" : rootWindow.pal.bgSidebar

                MouseArea {
                    anchors.fill: parent
                    onPressed: rootWindow.startSystemMove()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 10

                    Text {
                        text: typeof bridge !== "undefined" ? bridge.fileName : "Tinexus Photos"
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: 260
                    }

                    Item { Layout.fillWidth: true }

                    // Viewer Action Controls
                    Row {
                        spacing: 6

                        Repeater {
                            model: [
                                { label: "Open",    icon: "document-open", act: "open" },
                                { label: "-",       icon: "",              act: "zoomout" },
                                { label: Math.round(rootWindow.zoomFactor * 100) + "%", icon: "", act: "reset" },
                                { label: "+",       icon: "",              act: "zoomin" },
                                { label: "Rotate",  icon: "object-rotate-right", act: "rotateR" }
                            ]
                            delegate: Rectangle {
                                height: 28
                                width: actRow.implicitWidth + 16
                                radius: 7
                                color: actMouse.pressed
                                       ? rootWindow.pal.pressedFill
                                       : (actMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent")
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
                                        source: modelData.icon ? ("image://tinexus/" + modelData.icon) : ""
                                        sourceSize: Qt.size(14, 14)
                                    }
                                    Text {
                                        text: modelData.label
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: rootWindow.pal.textPrimary
                                        font.pixelSize: 12
                                    }
                                }

                                MouseArea {
                                    id: actMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.act === "open") bridge.openFileDialog()
                                        else if (modelData.act === "zoomout") rootWindow.zoomBy(1.0 / 1.2)
                                        else if (modelData.act === "reset") rootWindow.resetView()
                                        else if (modelData.act === "zoomin") rootWindow.zoomBy(1.2)
                                        else if (modelData.act === "rotateR") bridge.rotateRight()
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
                            color: rootWindow.accent
                            opacity: wallMouse.pressed ? 0.80 : (wallMouse.containsMouse ? 0.90 : 1.0)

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
                                onClicked: bridge.setAsWallpaper()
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

                    Image {
                        id: photoImg
                        readonly property bool quarterTurn: typeof bridge !== "undefined" && (Math.abs(Math.round(bridge.rotationAngle / 90)) % 2 === 1)
                        width: Math.max(1, (quarterTurn ? stage.height : stage.width) - 36)
                        height: Math.max(1, (quarterTurn ? stage.width : stage.height) - 36)
                        x: (stage.width - width) / 2 + rootWindow.panX
                        y: (stage.height - height) / 2 + rootWindow.panY
                        source: typeof bridge !== "undefined" ? bridge.currentImageUrl : ""
                        fillMode: Image.PreserveAspectFit
                        autoTransform: true
                        asynchronous: true
                        smooth: true
                        mipmap: true
                        scale: rootWindow.zoomFactor
                        rotation: typeof bridge !== "undefined" ? bridge.rotationAngle : 0

                        Behavior on width { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Behavior on height { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Behavior on rotation { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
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

                        onPressed: function(mouse) {
                            lastX = mouse.x
                            lastY = mouse.y
                            dragging = true
                        }
                        onPositionChanged: function(mouse) {
                            if (dragging && rootWindow.zoomFactor > 1.01) {
                                rootWindow.panX += (mouse.x - lastX)
                                rootWindow.panY += (mouse.y - lastY)
                                lastX = mouse.x
                                lastY = mouse.y
                            }
                        }
                        onReleased: dragging = false
                        onDoubleClicked: {
                            if (Math.abs(rootWindow.zoomFactor - 1.0) < 0.05) {
                                rootWindow.zoomBy(2.0)
                            } else {
                                rootWindow.resetView()
                            }
                        }
                        onWheel: function(wheel) {
                            if (wheel.angleDelta.y > 0) rootWindow.zoomBy(1.15)
                            else if (wheel.angleDelta.y < 0) rootWindow.zoomBy(1.0 / 1.15)
                        }
                    }

                    // Left / Right Folder Navigation Arrows
                    Rectangle {
                        anchors.left: parent.left; anchors.leftMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 40; radius: 20
                        visible: typeof bridge !== "undefined" && bridge.canGoPrev
                        color: prevArea.containsMouse ? rootWindow.pal.bgCard : Qt.rgba(rootWindow.pal.bgCard.r, rootWindow.pal.bgCard.g, rootWindow.pal.bgCard.b, 0.84)
                        border.color: rootWindow.pal.borderHairline; border.width: 1

                        Text { anchors.centerIn: parent; text: "‹"; color: rootWindow.pal.textPrimary; font.pixelSize: 22 }
                        MouseArea {
                            id: prevArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: bridge.prevImage()
                        }
                    }

                    Rectangle {
                        anchors.right: parent.right; anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40; height: 40; radius: 20
                        visible: typeof bridge !== "undefined" && bridge.canGoNext
                        color: nextArea.containsMouse ? rootWindow.pal.bgCard : Qt.rgba(rootWindow.pal.bgCard.r, rootWindow.pal.bgCard.g, rootWindow.pal.bgCard.b, 0.84)
                        border.color: rootWindow.pal.borderHairline; border.width: 1

                        Text { anchors.centerIn: parent; text: "›"; color: rootWindow.pal.textPrimary; font.pixelSize: 22 }
                        MouseArea {
                            id: nextArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: bridge.nextImage()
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
                        color: Qt.rgba(rootWindow.pal.bgCard.r, rootWindow.pal.bgCard.g, rootWindow.pal.bgCard.b, 0.88)
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1

                        Row {
                            id: infoRow
                            anchors.centerIn: parent
                            spacing: 12

                            Text {
                                text: (bridge.imageWidth > 0 && bridge.imageHeight > 0)
                                      ? (bridge.imageWidth + " × " + bridge.imageHeight)
                                      : "Unknown"
                                color: rootWindow.pal.textPrimary
                                font.pixelSize: 11
                            }
                            Text { text: bridge.formatStr; color: rootWindow.pal.textSecondary; font.pixelSize: 11; visible: text.length > 0 }
                            Text { text: bridge.fileSizeStr; color: rootWindow.pal.textSecondary; font.pixelSize: 11; visible: text.length > 0 }
                            Text {
                                text: (bridge.currentIndex + 1) + " / " + bridge.folderCount
                                color: rootWindow.pal.textSecondary
                                font.pixelSize: 11
                                visible: bridge.folderCount > 0
                            }
                            Text {
                                text: bridge.statusMessage
                                color: rootWindow.accent
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                visible: text.length > 0
                            }
                        }
                    }
                }
            }
        }
    }
}
