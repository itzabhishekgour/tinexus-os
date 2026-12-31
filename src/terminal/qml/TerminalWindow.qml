// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import tinexus.terminal
import "../../common/qml"

Window {
    id: root
    width: 860
    height: 540
    minimumWidth: 400
    minimumHeight: 260
    visible: true
    title: termBridge.windowTitle
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint

    property bool shellExited: !termBridge.shellRunning
    property bool menuOpen: false
    property real menuX: 0
    property real menuY: 0
    property real bellOpacity: 0.0

    readonly property bool isDark: termBridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, termBridge.accentIndex)

    function syncFocusState() {
        termBridge.setActiveFocus(root.active && root.visibility !== Window.Minimized);
    }

    function openContextMenu(x, y) {
        const maxX = Math.max(8, canvasHost.width - ctxMenu.width - 8);
        const maxY = Math.max(8, canvasHost.height - ctxMenu.height - 8);
        root.menuX = Math.max(8, Math.min(maxX, x));
        root.menuY = Math.max(8, Math.min(maxY, y));
        root.menuOpen = true;
    }

    function closeContextMenu() {
        root.menuOpen = false;
        canvas.forceActiveFocus();
    }

    onActiveChanged: syncFocusState()
    onVisibilityChanged: syncFocusState()
    Component.onCompleted: syncFocusState()

    TerminalBridge {
        id: termBridge
    }

    Connections {
        target: termBridge
        function onChildExited() {
            root.shellExited = true;
        }
        function onShellStateChanged() {
            root.shellExited = !termBridge.shellRunning;
        }
        function onBellRang() {
            bellAnim.restart();
        }
    }

    SequentialAnimation {
        id: bellAnim
        NumberAnimation { target: root; property: "bellOpacity"; from: 0.0; to: 0.14; duration: 60; easing.type: Easing.OutQuad }
        NumberAnimation { target: root; property: "bellOpacity"; from: 0.14; to: 0.0; duration: 220; easing.type: Easing.OutCubic }
    }

    RoundedWindowFrame {
        id: windowFrame
        cornerRadius: 12
        isSharp: root.visibility === Window.Maximized || root.visibility === Window.FullScreen
        fillColor: root.pal.bgCanvas
        borderColor: root.active ? root.acc.primary : root.pal.borderHairline
        Behavior on borderColor { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
        borderWidth: windowFrame.isSharp ? 0 : 1

        // Top CSD Header Bar
        Rectangle {
            id: headerBar
            width: parent.width
            height: 44
            color: root.pal.bgSidebar
            anchors.top: parent.top

            DragHandler {
                target: null
                onActiveChanged: if (active) root.startSystemMove()
            }

            // Monospace Shell Badge (left)
            Rectangle {
                id: shellBadge
                width: shellTagText.implicitWidth + 14
                height: 20
                radius: 6
                color: root.pal.hoverFill
                border.color: root.pal.borderHairline
                border.width: 1
                anchors {
                    left: parent.left
                    leftMargin: 14
                    verticalCenter: parent.verticalCenter
                }

                Text {
                    id: shellTagText
                    anchors.centerIn: parent
                    text: termBridge.fontSize === 10 ? "TTY" : (termBridge.fontSize + "pt")
                    textFormat: Text.PlainText
                    color: root.pal.textSecondary
                    font {
                        family: "JetBrains Mono"
                        pixelSize: 10
                        weight: Font.Medium
                    }
                }
            }

            // Dynamic Window Title (OSC 0/2)
            Text {
                text: termBridge.windowTitle
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignHCenter
                color: root.pal.textPrimary
                font {
                    pixelSize: 13
                    weight: Font.DemiBold
                    family: "Inter"
                }
                anchors {
                    left: shellBadge.right
                    leftMargin: 12
                    right: windowControls.left
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }
            }

            WindowControls {
                id: windowControls
                targetWindow: root
                isDark: root.isDark
                accentIndex: termBridge.accentIndex
                z: 5
                anchors {
                    right: parent.right
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }
            }

            Rectangle {
                height: 1
                color: root.pal.borderHairline
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
            }
        }

        // Terminal Canvas Host
        Item {
            id: canvasHost
            anchors {
                top: headerBar.bottom
                bottom: parent.bottom
                left: parent.left
                right: parent.right
                margins: 2
            }

            TerminalCanvas {
                id: canvas
                anchors.fill: parent
                bridge: termBridge
                focus: true

                Component.onCompleted: {
                    canvas.forceActiveFocus();
                }

                Connections {
                    target: canvas
                    function onContextMenuRequested(x, y) {
                        root.openContextMenu(x, y);
                    }
                }
            }

            // Visual Bell Overlay
            Rectangle {
                anchors.fill: parent
                color: root.acc.primary
                opacity: root.bellOpacity
                visible: opacity > 0.005
                z: 10
            }

            // Scrollback Track & Draggable Thumb
            Item {
                id: scrollTrack
                readonly property real totalLines: Math.max(1, termBridge.scrollbackSize + termBridge.rows)
                readonly property real thumbRatio: Math.max(0.08, Math.min(1.0, termBridge.rows / totalLines))
                readonly property real thumbH: Math.max(24, height * thumbRatio)
                readonly property real scrollRangePx: Math.max(1, height - thumbH)
                readonly property real scrollFrac: termBridge.scrollbackSize > 0
                                                   ? (1.0 - (termBridge.scrollOffset / termBridge.scrollbackSize))
                                                   : 1.0
                width: 10
                visible: termBridge.scrollbackSize > 0 && (termBridge.scrollOffset > 0 || scrollHover.hovered || scrollDragArea.pressed)
                z: 15
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    right: parent.right
                    topMargin: 6
                    bottomMargin: 6
                    rightMargin: 2
                }

                HoverHandler {
                    id: scrollHover
                }

                Rectangle {
                    id: scrollThumb
                    width: 4
                    height: scrollTrack.thumbH
                    radius: 2
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: scrollTrack.scrollFrac * scrollTrack.scrollRangePx
                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.34) : Qt.rgba(0, 0, 0, 0.28)
                }

                MouseArea {
                    id: scrollDragArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.ArrowCursor

                    function applyY(my) {
                        if (termBridge.scrollbackSize <= 0) return;
                        const frac = Math.max(0.0, Math.min(1.0, (my - scrollTrack.thumbH * 0.5) / scrollTrack.scrollRangePx));
                        const targetOffset = Math.round((1.0 - frac) * termBridge.scrollbackSize);
                        termBridge.setScrollOffset(targetOffset);
                    }

                    onPressed: function(mouse) { applyY(mouse.y); }
                    onPositionChanged: function(mouse) { if (pressed) applyY(mouse.y); }
                }
            }

            // Scrollback Jump-to-Bottom Pill
            Rectangle {
                id: jumpPill
                width: jumpRow.implicitWidth + 20
                height: 26
                radius: 13
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1
                visible: termBridge.scrollOffset > 0 && !root.shellExited
                z: 18
                anchors {
                    bottom: parent.bottom
                    bottomMargin: 12
                    horizontalCenter: parent.horizontalCenter
                }

                Accessible.role: Accessible.Button
                Accessible.name: "Jump to latest output"

                Row {
                    id: jumpRow
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        text: "Scrolled up " + termBridge.scrollOffset + " lines"
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 11 }
                    }
                    Text {
                        text: "Bottom"
                        textFormat: Text.PlainText
                        color: root.acc.primary
                        font { family: "Inter"; pixelSize: 11; weight: Font.DemiBold }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        termBridge.resetScroll();
                        canvas.forceActiveFocus();
                    }
                }
            }

            // Dismiss Scrim for Context Menu
            MouseArea {
                anchors.fill: parent
                visible: root.menuOpen
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                z: 28
                onPressed: root.closeContextMenu()
            }

            // Right-Click Context Menu
            Rectangle {
                id: ctxMenu
                x: root.menuX
                y: root.menuY
                width: 188
                height: ctxCol.implicitHeight + 12
                radius: 10
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1
                visible: root.menuOpen
                focus: root.menuOpen
                z: 30
                Keys.onEscapePressed: root.closeContextMenu()

                Column {
                    id: ctxCol
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: 6
                    }
                    spacing: 2

                    Repeater {
                        model: [
                            { label: "Copy", shortcut: "Ctrl+Shift+C", id: "copy", enabled: canvas.hasSelection },
                            { label: "Paste", shortcut: "Ctrl+Shift+V", id: "paste", enabled: termBridge.shellRunning },
                            { label: "Select All", shortcut: "", id: "selectAll", enabled: true },
                            { label: "Clear Scrollback", shortcut: "Ctrl+Shift+K", id: "clear", enabled: true },
                            { label: "Reset Zoom", shortcut: "Ctrl+0", id: "zoomReset", enabled: termBridge.fontSize !== 10 },
                            { label: "New Window", shortcut: "Ctrl+Shift+N", id: "newWin", enabled: true }
                        ]

                        delegate: Rectangle {
                            required property var modelData
                            width: ctxCol.width
                            height: 28
                            radius: 6
                            color: (itemHover.containsMouse && modelData.enabled) ? root.pal.hoverFill : "transparent"

                            Accessible.role: Accessible.MenuItem
                            Accessible.name: modelData.label

                            Text {
                                text: modelData.label
                                textFormat: Text.PlainText
                                color: modelData.enabled ? root.pal.textPrimary : root.pal.textDisabled
                                font { family: "Inter"; pixelSize: 12 }
                                anchors {
                                    left: parent.left
                                    leftMargin: 10
                                    verticalCenter: parent.verticalCenter
                                }
                            }

                            Text {
                                visible: modelData.shortcut !== ""
                                text: modelData.shortcut
                                textFormat: Text.PlainText
                                color: root.pal.textSecondary
                                font { family: "Inter"; pixelSize: 10 }
                                anchors {
                                    right: parent.right
                                    rightMargin: 10
                                    verticalCenter: parent.verticalCenter
                                }
                            }

                            MouseArea {
                                id: itemHover
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: modelData.enabled
                                cursorShape: modelData.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    root.closeContextMenu();
                                    if (modelData.id === "copy") canvas.copySelection();
                                    else if (modelData.id === "paste") termBridge.pasteFromClipboard(false);
                                    else if (modelData.id === "selectAll") canvas.selectAll();
                                    else if (modelData.id === "clear") {
                                        termBridge.clearScrollback();
                                        canvas.clearSelection();
                                    } else if (modelData.id === "zoomReset") termBridge.zoomReset();
                                    else if (modelData.id === "newWin") termBridge.openNewWindow();
                                    canvas.forceActiveFocus();
                                }
                            }
                        }
                    }
                }
            }

            // Inline Process Exited Banner with Restart / Close Actions
            Rectangle {
                id: exitBanner
                width: exitRow.implicitWidth + 24
                height: 36
                radius: 18
                color: root.pal.bgCard
                border.color: Qt.rgba(root.pal.error.r, root.pal.error.g, root.pal.error.b, 0.50)
                border.width: 1
                opacity: root.shellExited ? 1.0 : 0.0
                visible: opacity > 0.01
                z: 20
                Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                anchors {
                    top: parent.top
                    topMargin: 12
                    horizontalCenter: parent.horizontalCenter
                }

                Row {
                    id: exitRow
                    anchors.centerIn: parent
                    spacing: 10

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: termBridge.exitCode > 0
                              ? qsTr("Session exited (code %1)").arg(termBridge.exitCode)
                              : qsTr("Session exited")
                        textFormat: Text.PlainText
                        color: root.pal.error
                        font {
                            family: "Inter"
                            pixelSize: 12
                            weight: Font.Medium
                        }
                    }

                    Rectangle {
                        width: restartText.implicitWidth + 16
                        height: 24
                        radius: 12
                        color: restartArea.containsMouse ? root.pal.hoverFill : "transparent"
                        border.color: root.pal.borderHairline
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter

                        Accessible.role: Accessible.Button
                        Accessible.name: "Restart shell"

                        Text {
                            id: restartText
                            anchors.centerIn: parent
                            text: qsTr("Restart")
                            color: root.pal.textPrimary
                            font { family: "Inter"; pixelSize: 11; weight: Font.Medium }
                        }

                        MouseArea {
                            id: restartArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                canvas.clearSelection();
                                termBridge.restartShell();
                                canvas.forceActiveFocus();
                            }
                        }
                    }

                    Rectangle {
                        width: closeText.implicitWidth + 16
                        height: 24
                        radius: 12
                        color: closeArea.containsMouse ? root.pal.hoverFill : "transparent"
                        border.color: root.pal.borderHairline
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter

                        Accessible.role: Accessible.Button
                        Accessible.name: "Close window"

                        Text {
                            id: closeText
                            anchors.centerIn: parent
                            text: qsTr("Close")
                            color: root.pal.textSecondary
                            font { family: "Inter"; pixelSize: 11; weight: Font.Medium }
                        }

                        MouseArea {
                            id: closeArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.close()
                        }
                    }
                }
            }
        }
    }
}
