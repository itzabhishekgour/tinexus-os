// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

Item {
    id: modalRoot
    required property var pal
    required property var acc
    required property bool isDark
    required property var bridge
    property bool open: false
    property int activeTab: 0 // 0 = Settings, 1 = About

    signal closed()

    anchors.fill: parent
    visible: modalRoot.open
    z: 60

    function openToTab(tabIdx) {
        modalRoot.activeTab = (tabIdx === 1) ? 1 : 0;
        modalRoot.open = true;
        panel.forceActiveFocus();
    }

    function dismiss() {
        modalRoot.open = false;
        modalRoot.closed();
    }

    function applyPatch(patch) {
        if (!modalRoot.bridge) return;
        modalRoot.bridge.saveTerminalSettings(patch);
    }

    readonly property color panelBg: modalRoot.isDark ? modalRoot.pal.bgCard : modalRoot.pal.bgCanvas
    readonly property color cardBg: modalRoot.isDark ? modalRoot.pal.bgCanvas : modalRoot.pal.bgSidebar
    readonly property var fontPresets: ["JetBrains Mono", "Monospace", "Fira Code", "DejaVu Sans Mono", "Ubuntu Mono"]
    readonly property var scrollPresets: [1000, 5000, 10000, 50000, 100000]
    readonly property var opacityPresets: [0.75, 0.85, 0.92, 0.96, 1.0]

    // Scrim
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, modalRoot.isDark ? 0.50 : 0.28)

        MouseArea {
            anchors.fill: parent
            onClicked: modalRoot.dismiss()
        }
    }

    // Modal Panel
    Rectangle {
        id: panel
        width: Math.min(parent.width - 40, 520)
        height: Math.min(parent.height - 40, 480)
        radius: 14
        color: modalRoot.panelBg
        border.color: modalRoot.pal.borderHairline
        border.width: 1
        anchors.centerIn: parent
        focus: modalRoot.open
        Keys.onEscapePressed: modalRoot.dismiss()

        // Swallow clicks inside the panel
        MouseArea {
            anchors.fill: parent
        }

        // Top Bar with Segmented Tabs & Close
        Item {
            id: topRow
            height: 48
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
            }

            Rectangle {
                id: tabGroup
                height: 30
                width: 196
                radius: 8
                color: modalRoot.cardBg
                border.color: modalRoot.pal.borderHairline
                border.width: 1
                anchors.centerIn: parent

                Row {
                    anchors.fill: parent
                    anchors.margins: 2
                    spacing: 2

                    Repeater {
                        model: ["Settings", "About"]
                        delegate: Rectangle {
                            required property string modelData
                            required property int index
                            readonly property bool sel: modalRoot.activeTab === index
                            width: (tabGroup.width - 6) * 0.5
                            height: tabGroup.height - 4
                            radius: 6
                            color: sel ? modalRoot.panelBg : (tabHover.containsMouse ? modalRoot.pal.hoverFill : "transparent")
                            border.color: sel ? modalRoot.pal.borderHairline : "transparent"
                            border.width: sel ? 1 : 0

                            Text {
                                anchors.centerIn: parent
                                text: modelData
                                color: sel ? modalRoot.pal.textPrimary : modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12; weight: sel ? Font.DemiBold : Font.Normal }
                            }

                            MouseArea {
                                id: tabHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: modalRoot.activeTab = index
                            }
                        }
                    }
                }
            }

            Rectangle {
                width: 26
                height: 26
                radius: 13
                color: closeHover.containsMouse ? modalRoot.pal.hoverFill : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: "Close settings"
                anchors {
                    right: parent.right
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }

                Text {
                    anchors.centerIn: parent
                    text: "×"
                    color: modalRoot.pal.textSecondary
                    font { family: "Inter"; pixelSize: 16 }
                }

                MouseArea {
                    id: closeHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: modalRoot.dismiss()
                }
            }

            Rectangle {
                height: 1
                color: modalRoot.pal.borderHairline
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
            }
        }

        // Scrollable Body
        Flickable {
            id: bodyFlick
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: (modalRoot.activeTab === 0 ? settingsCol.implicitHeight : aboutCol.implicitHeight) + 28
            anchors {
                top: topRow.bottom
                bottom: footerRow.top
                left: parent.left
                right: parent.right
            }

            WheelHandler {
                target: null
                blocking: true
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function(event) {
                    const maxY = Math.max(0, bodyFlick.contentHeight - bodyFlick.height);
                    if (maxY <= 0) {
                        event.accepted = false;
                        return;
                    }
                    const dy = (event.pixelDelta && event.pixelDelta.y !== 0)
                               ? event.pixelDelta.y
                               : (event.angleDelta ? event.angleDelta.y * 0.5 : 0);
                    bodyFlick.contentY = Math.max(0, Math.min(maxY, bodyFlick.contentY - dy));
                    event.accepted = true;
                }
            }

            // ── Settings Tab ────────────────────────────────────────
            Column {
                id: settingsCol
                visible: modalRoot.activeTab === 0
                spacing: 12
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                    margins: 16
                }

                // Typography Card
                Rectangle {
                    width: parent.width
                    height: typoCol.implicitHeight + 22
                    radius: 10
                    color: modalRoot.cardBg
                    border.color: modalRoot.pal.borderHairline
                    border.width: 1

                    Column {
                        id: typoCol
                        spacing: 10
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: 12
                        }

                        Text {
                            text: "Typography"
                            color: modalRoot.pal.textPrimary
                            font { family: "Inter"; pixelSize: 12; weight: Font.DemiBold }
                        }

                        // Font Family Presets
                        Flow {
                            width: parent.width
                            spacing: 6
                            Repeater {
                                model: modalRoot.fontPresets
                                delegate: Rectangle {
                                    required property string modelData
                                    readonly property bool sel: modalRoot.bridge && modalRoot.bridge.fontFamily === modelData
                                    width: famTxt.implicitWidth + 16
                                    height: 26
                                    radius: 7
                                    color: sel ? modalRoot.acc.selected_tint : (famHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg)
                                    border.color: sel ? modalRoot.acc.primary : modalRoot.pal.borderHairline
                                    border.width: 1

                                    Text {
                                        id: famTxt
                                        anchors.centerIn: parent
                                        text: modelData
                                        color: sel ? modalRoot.acc.primary : modalRoot.pal.textPrimary
                                        font { family: "Inter"; pixelSize: 11; weight: sel ? Font.Medium : Font.Normal }
                                    }

                                    MouseArea {
                                        id: famHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: modalRoot.applyPatch({ fontFamily: modelData })
                                    }
                                }
                            }
                        }

                        // Font Size Stepper
                        Item {
                            width: parent.width
                            height: 28

                            Text {
                                text: "Font size"
                                color: modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Row {
                                spacing: 6
                                anchors {
                                    right: parent.right
                                    verticalCenter: parent.verticalCenter
                                }

                                Rectangle {
                                    width: 26; height: 24; radius: 6
                                    color: decHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg
                                    border.color: modalRoot.pal.borderHairline; border.width: 1
                                    Text { anchors.centerIn: parent; text: "-"; color: modalRoot.pal.textPrimary; font { pixelSize: 14 } }
                                    MouseArea {
                                        id: decHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.max(7, modalRoot.bridge.defaultFontSize - 1) })
                                    }
                                }

                                Text {
                                    width: 40; horizontalAlignment: Text.AlignHCenter
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: (modalRoot.bridge ? modalRoot.bridge.defaultFontSize : 10) + " pt"
                                    color: modalRoot.pal.textPrimary
                                    font { family: "JetBrains Mono"; pixelSize: 11 }
                                }

                                Rectangle {
                                    width: 26; height: 24; radius: 6
                                    color: incHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg
                                    border.color: modalRoot.pal.borderHairline; border.width: 1
                                    Text { anchors.centerIn: parent; text: "+"; color: modalRoot.pal.textPrimary; font { pixelSize: 14 } }
                                    MouseArea {
                                        id: incHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.min(32, modalRoot.bridge.defaultFontSize + 1) })
                                    }
                                }
                            }
                        }
                    }
                }

                // Cursor & Bell Card
                Rectangle {
                    width: parent.width
                    height: cursorCol.implicitHeight + 22
                    radius: 10
                    color: modalRoot.cardBg
                    border.color: modalRoot.pal.borderHairline
                    border.width: 1

                    Column {
                        id: cursorCol
                        spacing: 10
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: 12
                        }

                        Text {
                            text: "Cursor & Bell"
                            color: modalRoot.pal.textPrimary
                            font { family: "Inter"; pixelSize: 12; weight: Font.DemiBold }
                        }

                        // Cursor shape
                        Item {
                            width: parent.width
                            height: 28

                            Text {
                                text: "Cursor shape"
                                color: modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Row {
                                spacing: 4
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                Repeater {
                                    model: [
                                        { label: "Block", val: "block" },
                                        { label: "Underline", val: "underline" },
                                        { label: "Bar", val: "bar" }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool sel: modalRoot.bridge && modalRoot.bridge.configCursorShape === modelData.val
                                        width: csTxt.implicitWidth + 16; height: 24; radius: 6
                                        color: sel ? modalRoot.acc.selected_tint : (csHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg)
                                        border.color: sel ? modalRoot.acc.primary : modalRoot.pal.borderHairline; border.width: 1
                                        Text {
                                            id: csTxt; anchors.centerIn: parent; text: modelData.label
                                            color: sel ? modalRoot.acc.primary : modalRoot.pal.textPrimary
                                            font { family: "Inter"; pixelSize: 11; weight: sel ? Font.Medium : Font.Normal }
                                        }
                                        MouseArea {
                                            id: csHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: modalRoot.applyPatch({ cursorShape: modelData.val })
                                        }
                                    }
                                }
                            }
                        }

                        // Blink toggle
                        Item {
                            width: parent.width
                            height: 28
                            Text {
                                text: "Blinking cursor"
                                color: modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Rectangle {
                                readonly property bool on: modalRoot.bridge ? modalRoot.bridge.configCursorBlink : true
                                width: 40; height: 22; radius: 11
                                color: on ? modalRoot.acc.primary : modalRoot.panelBg
                                border.color: on ? modalRoot.acc.primary : modalRoot.pal.borderHairline; border.width: 1
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                Rectangle {
                                    width: 16; height: 16; radius: 8
                                    y: 3
                                    x: parent.on ? 21 : 3
                                    color: parent.on ? modalRoot.pal.jellyKnobTop : modalRoot.pal.textSecondary
                                    Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: if (modalRoot.bridge) modalRoot.applyPatch({ cursorBlink: !modalRoot.bridge.configCursorBlink })
                                }
                            }
                        }

                        // Visual Bell toggle (default OFF)
                        Item {
                            width: parent.width
                            height: 36
                            Column {
                                spacing: 1
                                anchors.verticalCenter: parent.verticalCenter
                                Text {
                                    text: "Visual bell"
                                    color: modalRoot.pal.textSecondary
                                    font { family: "Inter"; pixelSize: 12 }
                                }
                                Text {
                                    text: "Flash screen on terminal bell (BEL)"
                                    color: modalRoot.pal.textDisabled
                                    font { family: "Inter"; pixelSize: 10 }
                                }
                            }
                            Rectangle {
                                readonly property bool on: modalRoot.bridge ? modalRoot.bridge.visualBell : false
                                width: 40; height: 22; radius: 11
                                color: on ? modalRoot.acc.primary : modalRoot.panelBg
                                border.color: on ? modalRoot.acc.primary : modalRoot.pal.borderHairline; border.width: 1
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                Rectangle {
                                    width: 16; height: 16; radius: 8
                                    y: 3
                                    x: parent.on ? 21 : 3
                                    color: parent.on ? modalRoot.pal.jellyKnobTop : modalRoot.pal.textSecondary
                                    Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                }
                                MouseArea {
                                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                    onClicked: if (modalRoot.bridge) modalRoot.applyPatch({ visualBell: !modalRoot.bridge.visualBell })
                                }
                            }
                        }
                    }
                }

                // Layout & Scrollback Card
                Rectangle {
                    width: parent.width
                    height: layoutCol.implicitHeight + 22
                    radius: 10
                    color: modalRoot.cardBg
                    border.color: modalRoot.pal.borderHairline
                    border.width: 1

                    Column {
                        id: layoutCol
                        spacing: 10
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: 12
                        }

                        Text {
                            text: "Appearance & Scrollback"
                            color: modalRoot.pal.textPrimary
                            font { family: "Inter"; pixelSize: 12; weight: Font.DemiBold }
                        }

                        // Opacity presets
                        Item {
                            width: parent.width
                            height: 26
                            Text {
                                text: "Background opacity"
                                color: modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Row {
                                spacing: 4
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                Repeater {
                                    model: modalRoot.opacityPresets
                                    delegate: Rectangle {
                                        required property double modelData
                                        readonly property bool sel: modalRoot.bridge && Math.abs(modalRoot.bridge.windowOpacity - modelData) < 0.02
                                        width: opTxt.implicitWidth + 10; height: 24; radius: 6
                                        color: sel ? modalRoot.acc.selected_tint : (opHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg)
                                        border.color: sel ? modalRoot.acc.primary : modalRoot.pal.borderHairline; border.width: 1
                                        Text {
                                            id: opTxt; anchors.centerIn: parent
                                            text: Math.round(modelData * 100) + "%"
                                            color: sel ? modalRoot.acc.primary : modalRoot.pal.textPrimary
                                            font { family: "JetBrains Mono"; pixelSize: 10 }
                                        }
                                        MouseArea {
                                            id: opHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: modalRoot.applyPatch({ opacity: modelData })
                                        }
                                    }
                                }
                            }
                        }

                        // Padding X / Y
                        Item {
                            width: parent.width
                            height: 26
                            Text {
                                text: "Inner padding (H / V)"
                                color: modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Row {
                                spacing: 6
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                Repeater {
                                    model: [
                                        { label: "Compact", x: 6, y: 4 },
                                        { label: "Default", x: 10, y: 8 },
                                        { label: "Roomy", x: 18, y: 14 }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool sel: modalRoot.bridge && modalRoot.bridge.paddingX === modelData.x && modalRoot.bridge.paddingY === modelData.y
                                        width: pdTxt.implicitWidth + 14; height: 24; radius: 6
                                        color: sel ? modalRoot.acc.selected_tint : (pdHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg)
                                        border.color: sel ? modalRoot.acc.primary : modalRoot.pal.borderHairline; border.width: 1
                                        Text {
                                            id: pdTxt; anchors.centerIn: parent; text: modelData.label
                                            color: sel ? modalRoot.acc.primary : modalRoot.pal.textPrimary
                                            font { family: "Inter"; pixelSize: 11 }
                                        }
                                        MouseArea {
                                            id: pdHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: modalRoot.applyPatch({ paddingX: modelData.x, paddingY: modelData.y })
                                        }
                                    }
                                }
                            }
                        }

                        // Scrollback presets
                        Item {
                            width: parent.width
                            height: 26
                            Text {
                                text: "Scrollback lines"
                                color: modalRoot.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Row {
                                spacing: 4
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                Repeater {
                                    model: modalRoot.scrollPresets
                                    delegate: Rectangle {
                                        required property int modelData
                                        readonly property bool sel: modalRoot.bridge && modalRoot.bridge.scrollbackLimit === modelData
                                        width: sbTxt.implicitWidth + 10; height: 24; radius: 6
                                        color: sel ? modalRoot.acc.selected_tint : (sbHover.containsMouse ? modalRoot.pal.hoverFill : modalRoot.panelBg)
                                        border.color: sel ? modalRoot.acc.primary : modalRoot.pal.borderHairline; border.width: 1
                                        Text {
                                            id: sbTxt; anchors.centerIn: parent
                                            text: (modelData / 1000) + "k"
                                            color: sel ? modalRoot.acc.primary : modalRoot.pal.textPrimary
                                            font { family: "JetBrains Mono"; pixelSize: 10 }
                                        }
                                        MouseArea {
                                            id: sbHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: modalRoot.applyPatch({ scrollback: modelData })
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── About Tab ───────────────────────────────────────────
            Column {
                id: aboutCol
                visible: modalRoot.activeTab === 1
                spacing: 14
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                    margins: 16
                }

                Column {
                    width: parent.width
                    spacing: 6

                    Rectangle {
                        width: 52; height: 52; radius: 14
                        color: modalRoot.acc.selected_tint
                        border.color: Qt.rgba(modalRoot.acc.primary.r, modalRoot.acc.primary.g, modalRoot.acc.primary.b, 0.35)
                        border.width: 1
                        anchors.horizontalCenter: parent.horizontalCenter
                        Text {
                            anchors.centerIn: parent
                            text: ">_"
                            color: modalRoot.acc.primary
                            font { family: "JetBrains Mono"; pixelSize: 20; weight: Font.Bold }
                        }
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Tinexus Terminal"
                        color: modalRoot.pal.textPrimary
                        font { family: "Inter"; pixelSize: 16; weight: Font.DemiBold }
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Version " + (modalRoot.bridge ? modalRoot.bridge.appVersion : "0.1.0")
                        textFormat: Text.PlainText
                        color: modalRoot.pal.textSecondary
                        font { family: "Inter"; pixelSize: 11 }
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Wayland-native terminal emulator for Tinexus Platform"
                        color: modalRoot.pal.textDisabled
                        font { family: "Inter"; pixelSize: 11 }
                    }
                }

                // Technical Info Card
                Rectangle {
                    width: parent.width
                    height: infoGrid.implicitHeight + 20
                    radius: 10
                    color: modalRoot.cardBg
                    border.color: modalRoot.pal.borderHairline
                    border.width: 1

                    Grid {
                        id: infoGrid
                        columns: 2
                        rowSpacing: 7
                        columnSpacing: 14
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: 12
                        }

                        Text { text: "Backend"; color: modalRoot.pal.textSecondary; font { family: "Inter"; pixelSize: 11 } width: 92 }
                        Text { text: "PTY (/dev/pts) + libvterm (MIT)"; color: modalRoot.pal.textPrimary; font { family: "Inter"; pixelSize: 11 } }

                        Text { text: "UI Framework"; color: modalRoot.pal.textSecondary; font { family: "Inter"; pixelSize: 11 } width: 92 }
                        Text { text: "Qt 6 / QML"; color: modalRoot.pal.textPrimary; font { family: "Inter"; pixelSize: 11 } }

                        Text { text: "License"; color: modalRoot.pal.textSecondary; font { family: "Inter"; pixelSize: 11 } width: 92 }
                        Text { text: "GPL-2.0-or-later"; color: modalRoot.pal.textPrimary; font { family: "Inter"; pixelSize: 11 } }

                        Text { text: "Config file"; color: modalRoot.pal.textSecondary; font { family: "Inter"; pixelSize: 11 } width: 92 }
                        Text {
                            width: infoGrid.width - 106
                            text: modalRoot.bridge ? modalRoot.bridge.configPath : ""
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: modalRoot.acc.primary
                            font { family: "JetBrains Mono"; pixelSize: 10 }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (modalRoot.bridge) modalRoot.bridge.openConfigFolder()
                            }
                        }
                    }
                }

                // Keyboard Shortcuts Card
                Rectangle {
                    width: parent.width
                    height: scCol.implicitHeight + 20
                    radius: 10
                    color: modalRoot.cardBg
                    border.color: modalRoot.pal.borderHairline
                    border.width: 1

                    Column {
                        id: scCol
                        spacing: 6
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: 12
                        }

                        Text {
                            text: "Shortcuts"
                            color: modalRoot.pal.textPrimary
                            font { family: "Inter"; pixelSize: 12; weight: Font.DemiBold }
                        }

                        Repeater {
                            model: [
                                { k: "Ctrl+Shift+T", d: "New tab (inherits directory)" },
                                { k: "Ctrl+Shift+W", d: "Close active tab" },
                                { k: "Ctrl+Tab", d: "Switch tabs" },
                                { k: "Ctrl+Shift+F", d: "Search scrollback" },
                                { k: "Ctrl+Shift+C / V", d: "Copy / bracketed paste" },
                                { k: "Ctrl++ / - / 0", d: "Zoom in / out / reset" },
                                { k: "Ctrl+Click", d: "Open URL under cursor" },
                                { k: "Ctrl+,", d: "Open terminal settings" }
                            ]
                            delegate: Item {
                                required property var modelData
                                width: scCol.width
                                height: 18
                                Text {
                                    text: modelData.d
                                    color: modalRoot.pal.textSecondary
                                    font { family: "Inter"; pixelSize: 11 }
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: modelData.k
                                    color: modalRoot.pal.textPrimary
                                    font { family: "JetBrains Mono"; pixelSize: 10 }
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Footer
        Item {
            id: footerRow
            height: 46
            anchors {
                bottom: parent.bottom
                left: parent.left
                right: parent.right
            }

            Rectangle {
                height: 1
                color: modalRoot.pal.borderHairline
                anchors { top: parent.top; left: parent.left; right: parent.right }
            }

            Rectangle {
                visible: modalRoot.activeTab === 0
                width: resetTxt.implicitWidth + 20
                height: 28
                radius: 7
                color: resetHover.containsMouse ? modalRoot.pal.hoverFill : "transparent"
                border.color: modalRoot.pal.borderHairline
                border.width: 1
                anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }

                Text {
                    id: resetTxt
                    anchors.centerIn: parent
                    text: "Reset Defaults"
                    color: modalRoot.pal.textSecondary
                    font { family: "Inter"; pixelSize: 11; weight: Font.Medium }
                }

                MouseArea {
                    id: resetHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (modalRoot.bridge) modalRoot.bridge.resetTerminalSettings()
                }
            }

            Rectangle {
                visible: modalRoot.activeTab === 1
                width: cfgFolderTxt.implicitWidth + 20
                height: 28
                radius: 7
                color: cfgFolderHover.containsMouse ? modalRoot.pal.hoverFill : "transparent"
                border.color: modalRoot.pal.borderHairline
                border.width: 1
                anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }

                Text {
                    id: cfgFolderTxt
                    anchors.centerIn: parent
                    text: "Open Config Folder"
                    color: modalRoot.pal.textSecondary
                    font { family: "Inter"; pixelSize: 11; weight: Font.Medium }
                }

                MouseArea {
                    id: cfgFolderHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (modalRoot.bridge) modalRoot.bridge.openConfigFolder()
                }
            }

            Rectangle {
                width: doneTxt.implicitWidth + 28
                height: 28
                radius: 7
                color: modalRoot.acc.primary
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }

                Text {
                    id: doneTxt
                    anchors.centerIn: parent
                    text: "Done"
                    color: modalRoot.bridge ? modalRoot.bridge.accentBtnText : "#FFFFFF"
                    font { family: "Inter"; pixelSize: 12; weight: Font.DemiBold }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: modalRoot.dismiss()
                }
            }
        }
    }
}
