// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes
import "../../common/qml"

BaseModal {
    id: modalRoot
    objectName: "terminalSettingsModal"
    required property var pal
    required property var acc
    required property bool isDark
    required property var bridge
    property int activeTab: 0 // 0 = Appearance, 1 = Cursor & Bell, 2 = Behavior, 3 = About
    property string errorMessage: ""
    property real draftOpacity: 1.0
    property bool draggingOpacity: false

    open: false
    useWindowOverlay: false
    darkMode: modalRoot.isDark
    reducedMotion: modalRoot.bridge ? modalRoot.bridge.reducedMotion : false
    cardWidth: Math.min(Math.max(420, modalRoot.width - 36), 708)
    cardHeight: Math.min(Math.max(300, modalRoot.height - 28), 524)
    cardRadius: 12
    cardColor: modalRoot.pal.bgCanvas
    cardBorderColor: modalRoot.pal.borderHairline
    cardBorderWidth: 1
    clipContent: true
    initialFocusItem: doneBtn
    scrimOpacity: modalRoot.isDark ? 0.56 : 0.30

    function alphaCol(hex, alpha) {
        const c = Qt.color(hex)
        return Qt.rgba(c.r, c.g, c.b, alpha)
    }

    onCloseRequested: modalRoot.dismiss()

    readonly property var monoFonts: (modalRoot.bridge && modalRoot.bridge.availableMonoFonts)
                                     ? modalRoot.bridge.availableMonoFonts
                                     : ["Monospace"]
    readonly property string configuredFont: modalRoot.bridge ? modalRoot.bridge.fontFamily : "JetBrains Mono"
    readonly property bool configuredFontInstalled: modalRoot.monoFonts.indexOf(modalRoot.configuredFont) >= 0
                                                    || modalRoot.configuredFont.toLowerCase() === "monospace"
    readonly property int currentFontIndex: {
        const idx = modalRoot.monoFonts.indexOf(modalRoot.configuredFont)
        return idx >= 0 ? idx : 0
    }
    readonly property real effectiveOpacity: modalRoot.draggingOpacity
                                             ? modalRoot.draftOpacity
                                             : (modalRoot.bridge ? modalRoot.bridge.windowOpacity : 1.0)
    readonly property int animMs: modalRoot.reducedMotion ? 0 : 140
    readonly property var navItems: [
        { label: qsTr("Appearance"), icon: "appearance" },
        { label: qsTr("Cursor & Bell"), icon: "cursor" },
        { label: qsTr("Behavior"), icon: "behavior" },
        { label: qsTr("About"), icon: "about" }
    ]
    readonly property var scrollPresets: [1000, 5000, 10000, 50000, 100000]
    readonly property var paddingPresets: [
        { label: qsTr("Compact"), x: 6, y: 4 },
        { label: qsTr("Default"), x: 10, y: 8 },
        { label: qsTr("Roomy"), x: 18, y: 14 }
    ]
    readonly property var cursorOptions: [
        { label: qsTr("Block"), val: "block" },
        { label: qsTr("Underline"), val: "underline" },
        { label: qsTr("Bar"), val: "bar" }
    ]

    function openToTab(tabIdx) {
        modalRoot.errorMessage = ""
        modalRoot.draggingOpacity = false
        modalRoot.draftOpacity = modalRoot.bridge ? modalRoot.bridge.windowOpacity : 1.0
        if (tabIdx === 1) {
            modalRoot.activeTab = 3 // Open directly to About when invoked from About menu item
        } else {
            modalRoot.activeTab = 0
        }
        modalRoot.open = true
        bodyFlick.contentY = 0
    }

    function dismiss() {
        modalRoot.draggingOpacity = false
        modalRoot.errorMessage = ""
        modalRoot.open = false
    }

    function applyPatch(patch) {
        if (!modalRoot.bridge) return false
        const ok = modalRoot.bridge.saveTerminalSettings(patch)
        if (!ok) {
            modalRoot.errorMessage = qsTr("Could not save settings to terminal.toml.")
            return false
        }
        modalRoot.errorMessage = ""
        return true
    }

    function selectSection(idx) {
        modalRoot.activeTab = idx
        bodyFlick.contentY = 0
    }

    onActiveTabChanged: bodyFlick.contentY = 0

    // ── Tinexus-matched Reusable Inline Components ─────────────────────────
    component SettingsCard: Rectangle {
        id: cardRoot
        Layout.fillWidth: true
        radius: 12
        color: modalRoot.pal.bgCard
        border.color: modalRoot.pal.borderHairline
        border.width: 1
        default property alias content: innerBox.data
        property int pad: 0
        implicitHeight: innerBox.implicitHeight + pad * 2

        // Subtle 1px inner top specular highlight matching TinexusCard.qml
        Rectangle {
            anchors {
                top: parent.top
                topMargin: 1
                left: parent.left
                leftMargin: 10
                right: parent.right
                rightMargin: 10
            }
            height: 1
            color: modalRoot.pal.borderSubtle
        }

        ColumnLayout {
            id: innerBox
            anchors.fill: parent
            anchors.margins: cardRoot.pad
            spacing: 0
        }
    }

    component SettingsRow: Item {
        id: rowRoot
        property string title: ""
        property string subtitle: ""
        property bool showDivider: true
        default property alias trailing: controlSlot.data

        Layout.fillWidth: true
        implicitHeight: Math.max(subtitle.length > 0 ? 48 : 42, rowLayout.implicitHeight + 12)

        RowLayout {
            id: rowLayout
            anchors {
                fill: parent
                leftMargin: 16
                rightMargin: 16
            }
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 120
                Layout.alignment: Qt.AlignVCenter
                spacing: 2

                Text {
                    text: rowRoot.title
                    textFormat: Text.PlainText
                    color: modalRoot.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.sp(13)
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Text {
                    visible: rowRoot.subtitle.length > 0
                    text: rowRoot.subtitle
                    textFormat: Text.PlainText
                    color: modalRoot.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: Theme.sp(11)
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }

            RowLayout {
                id: controlSlot
                spacing: 6
                Layout.alignment: Qt.AlignVCenter
            }
        }

        Rectangle {
            visible: rowRoot.showDivider
            anchors {
                left: parent.left
                leftMargin: 16
                right: parent.right
                rightMargin: 16
                bottom: parent.bottom
            }
            height: 1
            color: modalRoot.pal.borderSubtle
        }
    }

    component ActionBtn: Rectangle {
        id: btnRoot
        property string text: ""
        property bool primary: false
        signal clicked()

        readonly property color fgColor: btnRoot.primary ? modalRoot.acc.btn_text : modalRoot.pal.textPrimary

        implicitWidth: Math.max(76, btnLbl.implicitWidth + 24)
        implicitHeight: 30
        radius: 7
        activeFocusOnTab: btnRoot.enabled
        Accessible.role: Accessible.Button
        Accessible.name: btnRoot.text

        scale: (btnRoot.enabled && btnArea.pressed) ? 0.97 : 1.0
        Behavior on scale {
            enabled: !modalRoot.reducedMotion
            NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
        }

        color: {
            if (btnArea.pressed) return btnRoot.primary ? modalRoot.acc.pressed : modalRoot.pal.pressedFill
            if (btnArea.containsMouse) return btnRoot.primary ? modalRoot.acc.hover : modalRoot.pal.hoverFill
            return btnRoot.primary ? modalRoot.acc.primary : modalRoot.pal.bgSidebar
        }
        border.color: btnRoot.activeFocus
                      ? modalRoot.acc.focus_ring
                      : (btnRoot.primary ? modalRoot.acc.primary : modalRoot.pal.borderHairline)
        border.width: btnRoot.activeFocus ? 2 : 1

        Keys.onReturnPressed: (event) => { btnRoot.clicked(); event.accepted = true }
        Keys.onEnterPressed: (event) => { btnRoot.clicked(); event.accepted = true }
        Keys.onSpacePressed: (event) => { btnRoot.clicked(); event.accepted = true }

        Text {
            id: btnLbl
            anchors.centerIn: parent
            text: btnRoot.text
            textFormat: Text.PlainText
            color: btnRoot.fgColor
            font.family: "Inter"
            font.pixelSize: Theme.sp(12)
            font.weight: Font.Medium
        }

        MouseArea {
            id: btnArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: btnRoot.clicked()
        }
    }

    // JellyFluid toggle switch matching TinexusSwitch.qml
    component JellySwitch: Item {
        id: swRoot
        property bool checked: false
        property string accessibleName: ""
        signal toggled(bool nextValue)

        property real _sx: 1.0
        property real _sy: 1.0

        implicitWidth: 46
        implicitHeight: 26
        activeFocusOnTab: true
        Accessible.role: Accessible.CheckBox
        Accessible.checked: swRoot.checked
        Accessible.name: swRoot.accessibleName

        function flip() {
            swRoot.toggled(!swRoot.checked)
        }

        onCheckedChanged: {
            if (!modalRoot.reducedMotion) {
                swSquash.restart()
            } else {
                swSquash.stop()
                swRoot._sx = 1.0
                swRoot._sy = 1.0
            }
        }

        ParallelAnimation {
            id: swSquash
            SequentialAnimation {
                NumberAnimation { target: swRoot; property: "_sx"; to: 1.32; duration: 120; easing.type: Easing.OutQuad }
                NumberAnimation { target: swRoot; property: "_sx"; to: 0.90; duration: 120; easing.type: Easing.InOutQuad }
                NumberAnimation { target: swRoot; property: "_sx"; to: 1.00; duration: 120; easing.type: Easing.OutCubic }
            }
            SequentialAnimation {
                NumberAnimation { target: swRoot; property: "_sy"; to: 0.82; duration: 120; easing.type: Easing.OutQuad }
                NumberAnimation { target: swRoot; property: "_sy"; to: 1.10; duration: 120; easing.type: Easing.InOutQuad }
                NumberAnimation { target: swRoot; property: "_sy"; to: 1.00; duration: 120; easing.type: Easing.OutCubic }
            }
        }

        Keys.onReturnPressed: (event) => { swRoot.flip(); event.accepted = true }
        Keys.onEnterPressed: (event) => { swRoot.flip(); event.accepted = true }
        Keys.onSpacePressed: (event) => { swRoot.flip(); event.accepted = true }

        Rectangle {
            anchors.fill: parent
            radius: height * 0.5
            color: swRoot.checked ? modalRoot.acc.primary : modalRoot.pal.borderHairline
            border.color: swRoot.checked
                          ? Qt.rgba(Qt.color(modalRoot.pal.jellyHighlight).r,
                                    Qt.color(modalRoot.pal.jellyHighlight).g,
                                    Qt.color(modalRoot.pal.jellyHighlight).b, 0.28)
                          : modalRoot.pal.borderHairline
            border.width: 1

            Behavior on color {
                enabled: !modalRoot.reducedMotion
                ColorAnimation { duration: 160; easing.type: Easing.OutCubic }
            }

            // Soft contact shadow
            Rectangle {
                x: knob.x
                y: knob.y + 1.5
                width: knob.width
                height: knob.height
                radius: knob.radius
                color: Qt.rgba(0, 0, 0, modalRoot.isDark ? 0.28 : 0.14)
                transform: Scale {
                    origin.x: knob.width * 0.5
                    origin.y: knob.height * 0.5
                    xScale: modalRoot.reducedMotion ? 1.0 : swRoot._sx
                    yScale: modalRoot.reducedMotion ? 1.0 : swRoot._sy
                }
            }

            Rectangle {
                id: knob
                readonly property real pad: 3
                width: swMouse.pressed ? 24 : 20
                height: 20
                radius: 10
                y: pad
                x: swRoot.checked ? (parent.width - width - pad) : pad
                border.color: Qt.rgba(0, 0, 0, 0.12)
                border.width: 1
                gradient: Gradient {
                    orientation: Gradient.Vertical
                    GradientStop { position: 0.0; color: modalRoot.pal.jellyKnobTop }
                    GradientStop {
                        position: 1.0
                        color: Qt.rgba(
                            Qt.color(modalRoot.pal.jellyKnobTop).r * 0.82 + Qt.color(modalRoot.acc.primary).r * 0.18,
                            Qt.color(modalRoot.pal.jellyKnobTop).g * 0.82 + Qt.color(modalRoot.acc.primary).g * 0.18,
                            Qt.color(modalRoot.pal.jellyKnobTop).b * 0.82 + Qt.color(modalRoot.acc.primary).b * 0.18,
                            1.0
                        )
                    }
                }
                transform: Scale {
                    origin.x: knob.width * 0.5
                    origin.y: knob.height * 0.5
                    xScale: modalRoot.reducedMotion ? 1.0 : swRoot._sx
                    yScale: modalRoot.reducedMotion ? 1.0 : swRoot._sy
                }
                Behavior on x {
                    enabled: !modalRoot.reducedMotion
                    NumberAnimation { duration: 210; easing.type: Easing.OutBack; easing.overshoot: 1.2 }
                }
                Behavior on width {
                    enabled: !modalRoot.reducedMotion
                    NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
                }
            }
        }

        Rectangle {
            visible: swRoot.activeFocus
            anchors.fill: parent
            anchors.margins: -3
            radius: height * 0.5 + 3
            color: "transparent"
            border.color: modalRoot.acc.focus_ring
            border.width: 2
        }

        MouseArea {
            id: swMouse
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: swRoot.flip()
        }
    }

    component NavIcon: Item {
        id: niRoot
        property string kind: "appearance"
        property color strokeColor: modalRoot.pal.textSecondary
        width: 16
        height: 16
        Accessible.ignored: true

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            // Appearance: monitor/sliders icon
            ShapePath {
                strokeColor: niRoot.kind === "appearance" ? niRoot.strokeColor : "transparent"
                strokeWidth: 1.4
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 2.5; startY: 5
                PathLine { x: 13.5; y: 5 }
                PathMove { x: 2.5; y: 11 }
                PathLine { x: 13.5; y: 11 }
            }
            ShapePath {
                strokeColor: niRoot.kind === "appearance" ? niRoot.strokeColor : "transparent"
                strokeWidth: 1.4
                fillColor: modalRoot.pal.bgSidebar
                startX: 5; startY: 3
                PathLine { x: 7.5; y: 3 }
                PathLine { x: 7.5; y: 7 }
                PathLine { x: 5; y: 7 }
                PathLine { x: 5; y: 3 }
                PathMove { x: 8.5; y: 9 }
                PathLine { x: 11; y: 9 }
                PathLine { x: 11; y: 13 }
                PathLine { x: 8.5; y: 13 }
                PathLine { x: 8.5; y: 9 }
            }

            // Cursor & Bell: terminal prompt cursor
            ShapePath {
                strokeColor: niRoot.kind === "cursor" ? niRoot.strokeColor : "transparent"
                strokeWidth: 1.4
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 3; startY: 4.5
                PathLine { x: 7; y: 8 }
                PathLine { x: 3; y: 11.5 }
                PathMove { x: 8.5; y: 11.5 }
                PathLine { x: 13; y: 11.5 }
            }

            // Behavior: stacked history lines
            ShapePath {
                strokeColor: niRoot.kind === "behavior" ? niRoot.strokeColor : "transparent"
                strokeWidth: 1.4
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                startX: 3; startY: 4.5
                PathLine { x: 13; y: 4.5 }
                PathMove { x: 3; y: 8 }
                PathLine { x: 13; y: 8 }
                PathMove { x: 3; y: 11.5 }
                PathLine { x: 9.5; y: 11.5 }
            }

            // About: info circle
            ShapePath {
                strokeColor: niRoot.kind === "about" ? niRoot.strokeColor : "transparent"
                strokeWidth: 1.4
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathAngleArc {
                    centerX: 8; centerY: 8
                    radiusX: 5.5; radiusY: 5.5
                    startAngle: 0; sweepAngle: 360
                }
            }
            ShapePath {
                strokeColor: niRoot.kind === "about" ? niRoot.strokeColor : "transparent"
                strokeWidth: 1.45
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                startX: 8; startY: 7.5
                PathLine { x: 8; y: 11 }
                PathMove { x: 8; y: 5.0 }
                PathLine { x: 8; y: 5.2 }
            }
        }
    }

    component SpecLine: Item {
        id: spRoot
        property string label: ""
        property string value: ""
        property bool mono: false
        property bool clickable: false
        property bool showDivider: true
        signal activated()

        Layout.fillWidth: true
        implicitHeight: 40

        RowLayout {
            anchors {
                fill: parent
                leftMargin: 16
                rightMargin: 16
            }
            spacing: 12

            Text {
                text: spRoot.label
                textFormat: Text.PlainText
                color: modalRoot.pal.textSecondary
                font.family: "Inter"
                font.pixelSize: Theme.sp(12)
                Layout.preferredWidth: 108
            }

            Text {
                text: spRoot.value
                textFormat: Text.PlainText
                color: spRoot.clickable ? modalRoot.acc.primary : modalRoot.pal.textPrimary
                font.family: spRoot.mono ? "JetBrains Mono" : "Inter"
                font.pixelSize: spRoot.mono ? 11 : Theme.sp(12)
                font.weight: spRoot.mono ? Font.Normal : Font.Medium
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
                Layout.fillWidth: true

                MouseArea {
                    anchors.fill: parent
                    enabled: spRoot.clickable
                    cursorShape: spRoot.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: spRoot.activated()
                }
            }
        }

        Rectangle {
            visible: spRoot.showDivider
            anchors {
                left: parent.left
                leftMargin: 16
                right: parent.right
                rightMargin: 16
                bottom: parent.bottom
            }
            height: 1
            color: modalRoot.pal.borderSubtle
        }
    }

    // ── Two-Pane Tinexus Settings Shell ────────────────────────────────────
    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Left Sidebar
        Rectangle {
            id: sidebarPane
            Layout.fillHeight: true
            Layout.preferredWidth: 184
            color: modalRoot.pal.bgSidebar

            // Brand Header
            RowLayout {
                id: sidebarHeader
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                    topMargin: 14
                    leftMargin: 14
                    rightMargin: 14
                }
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 30
                    Layout.preferredHeight: 30
                    radius: 8
                    color: modalRoot.acc.selected_tint
                    border.color: modalRoot.alphaCol(modalRoot.acc.primary, 0.30)
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: ">_"
                        color: modalRoot.acc.primary
                        font.family: "JetBrains Mono"
                        font.pixelSize: 11
                        font.weight: Font.Bold
                    }
                }

                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Text {
                        text: qsTr("Terminal")
                        color: modalRoot.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(13)
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: qsTr("Settings")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(11)
                    }
                }
            }

            // Navigation List
            Column {
                anchors {
                    top: sidebarHeader.bottom
                    topMargin: 16
                    left: parent.left
                    right: parent.right
                    leftMargin: 10
                    rightMargin: 10
                }
                spacing: 3

                Repeater {
                    model: modalRoot.navItems
                    delegate: Rectangle {
                        id: navRow
                        required property var modelData
                        required property int index
                        readonly property bool active: modalRoot.activeTab === navRow.index

                        width: parent.width
                        height: 34
                        radius: 8
                        activeFocusOnTab: true
                        Accessible.role: Accessible.ListItem
                        Accessible.name: navRow.modelData.label
                        color: navRow.active
                               ? modalRoot.acc.selected_tint
                               : (navMouse.containsMouse ? modalRoot.pal.hoverFill : "transparent")
                        border.color: navRow.activeFocus ? modalRoot.acc.focus_ring : "transparent"
                        border.width: navRow.activeFocus ? 2 : 0

                        Behavior on color {
                            enabled: !modalRoot.reducedMotion
                            ColorAnimation { duration: 100 }
                        }

                        Keys.onReturnPressed: (event) => { modalRoot.selectSection(navRow.index); event.accepted = true }
                        Keys.onEnterPressed: (event) => { modalRoot.selectSection(navRow.index); event.accepted = true }
                        Keys.onSpacePressed: (event) => { modalRoot.selectSection(navRow.index); event.accepted = true }

                        RowLayout {
                            anchors {
                                fill: parent
                                leftMargin: 10
                                rightMargin: 10
                            }
                            spacing: 9

                            NavIcon {
                                kind: navRow.modelData.icon
                                strokeColor: navRow.active ? modalRoot.acc.primary : modalRoot.pal.textSecondary
                            }

                            Text {
                                text: navRow.modelData.label
                                textFormat: Text.PlainText
                                color: navRow.active ? modalRoot.pal.textPrimary : modalRoot.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: Theme.sp(12)
                                font.weight: navRow.active ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        MouseArea {
                            id: navMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: modalRoot.selectSection(navRow.index)
                        }
                    }
                }
            }

            // Subtle Version Footer
            Text {
                text: "v" + (modalRoot.bridge ? modalRoot.bridge.appVersion : "0.1.0")
                textFormat: Text.PlainText
                color: modalRoot.pal.textDisabled
                font.family: "JetBrains Mono"
                font.pixelSize: 10
                anchors {
                    left: parent.left
                    leftMargin: 14
                    bottom: parent.bottom
                    bottomMargin: 14
                }
            }

            // Right hairline divider
            Rectangle {
                width: 1
                color: modalRoot.pal.borderHairline
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    right: parent.right
                }
            }
        }

        // Right Content Pane
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Content Header Bar
            Item {
                id: paneHeader
                height: 46
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                }

                Text {
                    text: modalRoot.navItems[modalRoot.activeTab].label
                    textFormat: Text.PlainText
                    color: modalRoot.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.sp(15)
                    font.weight: Font.DemiBold
                    anchors {
                        left: parent.left
                        leftMargin: 20
                        verticalCenter: parent.verticalCenter
                    }
                }

                Rectangle {
                    width: 28
                    height: 28
                    radius: 14
                    color: closeArea.containsMouse ? modalRoot.pal.hoverFill : "transparent"
                    border.color: closeBtn.activeFocus ? modalRoot.acc.focus_ring : "transparent"
                    border.width: closeBtn.activeFocus ? 2 : 0
                    id: closeBtn
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close settings")
                    anchors {
                        right: parent.right
                        rightMargin: 14
                        verticalCenter: parent.verticalCenter
                    }

                    Keys.onReturnPressed: (event) => { modalRoot.dismiss(); event.accepted = true }
                    Keys.onEnterPressed: (event) => { modalRoot.dismiss(); event.accepted = true }
                    Keys.onSpacePressed: (event) => { modalRoot.dismiss(); event.accepted = true }

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 17
                    }

                    MouseArea {
                        id: closeArea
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
                contentHeight: {
                    const activeCol = modalRoot.activeTab === 0 ? appearanceCol
                                    : modalRoot.activeTab === 1 ? cursorCol
                                    : modalRoot.activeTab === 2 ? behaviorCol
                                                                : aboutCol
                    return activeCol.implicitHeight + 24
                }
                anchors {
                    top: paneHeader.bottom
                    bottom: paneFooter.top
                    left: parent.left
                    right: parent.right
                }

                WheelHandler {
                    target: null
                    blocking: true
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        const maxY = Math.max(0, bodyFlick.contentHeight - bodyFlick.height)
                        if (maxY <= 0) {
                            event.accepted = false
                            return
                        }
                        const dy = (event.pixelDelta && event.pixelDelta.y !== 0)
                                   ? event.pixelDelta.y
                                   : (event.angleDelta ? event.angleDelta.y * 0.5 : 0)
                        bodyFlick.contentY = Math.max(0, Math.min(maxY, bodyFlick.contentY - dy))
                        event.accepted = true
                    }
                }

                // ── Page 0: Appearance ─────────────────────────────────────
                ColumnLayout {
                    id: appearanceCol
                    visible: modalRoot.activeTab === 0
                    width: bodyFlick.width - 40
                    x: 20
                    y: 12
                    spacing: 10

                    // Live Preview Card (shows real font, size, opacity, padding, cursor)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 74
                        radius: 12
                        color: modalRoot.isDark ? "#2D2926" : "#CFCAC0"
                        border.color: modalRoot.pal.borderHairline
                        border.width: 1
                        clip: true

                        // Subtle diagonal backdrop so opacity changes are unmistakably visible
                        Rectangle {
                            anchors.fill: parent
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: modalRoot.isDark ? "#33415C" : "#9BB9DB" }
                                GradientStop { position: 0.5; color: modalRoot.isDark ? "#4A3A31" : "#D4C6B4" }
                                GradientStop { position: 1.0; color: modalRoot.isDark ? "#28463B" : "#9DC4B3" }
                            }
                        }

                        // Translucent simulated terminal canvas
                        Rectangle {
                            anchors.fill: parent
                            color: modalRoot.alphaCol(modalRoot.pal.bgCanvas, modalRoot.effectiveOpacity)

                            Column {
                                anchors {
                                    fill: parent
                                    leftMargin: modalRoot.bridge ? Math.max(8, modalRoot.bridge.paddingX + 4) : 14
                                    rightMargin: modalRoot.bridge ? Math.max(8, modalRoot.bridge.paddingX + 4) : 14
                                    topMargin: modalRoot.bridge ? Math.max(6, modalRoot.bridge.paddingY + 2) : 10
                                    bottomMargin: modalRoot.bridge ? Math.max(6, modalRoot.bridge.paddingY + 2) : 10
                                }
                                spacing: 4

                                Text {
                                    text: "user@tinexus:~$ echo \"Hello, Tinexus\""
                                    textFormat: Text.PlainText
                                    color: modalRoot.pal.success
                                    font.family: modalRoot.configuredFont
                                    font.pixelSize: Math.max(9, Math.min(18, modalRoot.bridge ? modalRoot.bridge.defaultFontSize + 1 : 11))
                                }

                                Row {
                                    spacing: 4
                                    Text {
                                        text: "user@tinexus:~$"
                                        textFormat: Text.PlainText
                                        color: modalRoot.acc.primary
                                        font.family: modalRoot.configuredFont
                                        font.pixelSize: Math.max(9, Math.min(18, modalRoot.bridge ? modalRoot.bridge.defaultFontSize + 1 : 11))
                                    }
                                    Text {
                                        text: "ls"
                                        textFormat: Text.PlainText
                                        color: modalRoot.pal.textPrimary
                                        font.family: modalRoot.configuredFont
                                        font.pixelSize: Math.max(9, Math.min(18, modalRoot.bridge ? modalRoot.bridge.defaultFontSize + 1 : 11))
                                    }
                                    Item {
                                        width: 8
                                        height: Math.max(12, Math.min(22, (modalRoot.bridge ? modalRoot.bridge.defaultFontSize + 4 : 14)))
                                        readonly property string shape: modalRoot.bridge ? modalRoot.bridge.configCursorShape : "block"
                                        Rectangle {
                                            visible: parent.shape === "block"
                                            anchors.fill: parent
                                            color: modalRoot.acc.primary
                                            opacity: 0.85
                                        }
                                        Rectangle {
                                            visible: parent.shape === "underline"
                                            height: 2.5
                                            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                                            color: modalRoot.acc.primary
                                        }
                                        Rectangle {
                                            visible: parent.shape === "bar"
                                            width: 2
                                            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
                                            color: modalRoot.acc.primary
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            anchors { right: parent.right; top: parent.top; margins: 8 }
                            height: 20
                            width: prevLbl.implicitWidth + 14
                            radius: 10
                            color: modalRoot.alphaCol(modalRoot.pal.bgCard, 0.90)
                            border.color: modalRoot.pal.borderHairline
                            border.width: 1
                            Text {
                                id: prevLbl
                                anchors.centerIn: parent
                                text: qsTr("Live preview")
                                color: modalRoot.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                        }
                    }

                    Text {
                        text: qsTr("Typography")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        SettingsRow {
                            title: qsTr("Font family")
                            subtitle: modalRoot.configuredFontInstalled
                                      ? qsTr("Installed monospace fonts only")
                                      : qsTr("'%1' is not installed; using system fallback").arg(modalRoot.configuredFont)

                            ComboBox {
                                id: fontCombo
                                implicitWidth: 196
                                implicitHeight: 30
                                model: modalRoot.monoFonts
                                currentIndex: modalRoot.currentFontIndex
                                Accessible.name: qsTr("Font family")
                                onActivated: (idx) => {
                                    if (idx >= 0 && idx < modalRoot.monoFonts.length) {
                                        modalRoot.applyPatch({ fontFamily: modalRoot.monoFonts[idx] })
                                    }
                                }

                                contentItem: Text {
                                    leftPadding: 10
                                    rightPadding: 26
                                    text: fontCombo.displayText
                                    textFormat: Text.PlainText
                                    color: modalRoot.pal.textPrimary
                                    font.family: fontCombo.displayText
                                    font.pixelSize: Theme.sp(12)
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }

                                indicator: Text {
                                    x: fontCombo.width - width - 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "▾"
                                    color: modalRoot.pal.textSecondary
                                    font.pixelSize: 12
                                }

                                background: Rectangle {
                                    radius: 6
                                    color: fontCombo.down
                                           ? modalRoot.pal.pressedFill
                                           : (fontCombo.hovered ? modalRoot.pal.hoverFill : modalRoot.pal.inputBg)
                                    border.color: fontCombo.visualFocus ? modalRoot.acc.focus_ring : modalRoot.pal.borderHairline
                                    border.width: fontCombo.visualFocus ? 2 : 1
                                }

                                delegate: ItemDelegate {
                                    width: ListView.view ? ListView.view.width : fontCombo.width
                                    height: 30
                                    highlighted: fontCombo.highlightedIndex === index

                                    contentItem: RowLayout {
                                        spacing: 8
                                        Text {
                                            text: fontCombo.currentIndex === index ? "✓" : ""
                                            color: highlighted ? modalRoot.acc.btn_text : modalRoot.acc.primary
                                            font.pixelSize: 11
                                            font.bold: true
                                            Layout.preferredWidth: 12
                                        }
                                        Text {
                                            text: modelData
                                            textFormat: Text.PlainText
                                            color: highlighted ? modalRoot.acc.btn_text : modalRoot.pal.textPrimary
                                            font.family: modelData
                                            font.pixelSize: Theme.sp(12)
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }

                                    background: Rectangle {
                                        radius: 5
                                        color: highlighted
                                               ? modalRoot.acc.primary
                                               : (hovered
                                                  ? modalRoot.pal.hoverFill
                                                  : (fontCombo.currentIndex === index ? modalRoot.acc.selected_tint : "transparent"))
                                    }
                                }

                                popup: Popup {
                                    y: fontCombo.height + 4
                                    width: Math.max(fontCombo.width, 224)
                                    implicitHeight: Math.min(contentItem.implicitHeight + 8, 220)
                                    padding: 4

                                    contentItem: ListView {
                                        clip: true
                                        implicitHeight: contentHeight
                                        boundsBehavior: Flickable.StopAtBounds
                                        model: fontCombo.popup.visible ? fontCombo.delegateModel : null
                                        currentIndex: fontCombo.highlightedIndex
                                        ScrollIndicator.vertical: ScrollIndicator {}
                                    }

                                    background: Rectangle {
                                        radius: 8
                                        color: modalRoot.pal.bgCard
                                        border.color: modalRoot.pal.borderHairline
                                        border.width: 1
                                    }
                                }
                            }
                        }

                        SettingsRow {
                            title: qsTr("Default font size")
                            subtitle: qsTr("Ctrl++ / Ctrl+- zooms temporarily")
                            showDivider: false

                            Rectangle {
                                implicitWidth: 116
                                implicitHeight: 30
                                radius: 7
                                color: modalRoot.pal.inputBg
                                border.color: modalRoot.pal.borderHairline
                                border.width: 1

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    spacing: 0

                                    Rectangle {
                                        Layout.preferredWidth: 28
                                        Layout.fillHeight: true
                                        radius: 5
                                        activeFocusOnTab: true
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("Decrease font size")
                                        color: decMouse.containsMouse ? modalRoot.pal.hoverFill : "transparent"
                                        border.color: activeFocus ? modalRoot.acc.focus_ring : "transparent"
                                        border.width: activeFocus ? 2 : 0
                                        Text { anchors.centerIn: parent; text: "-"; color: modalRoot.pal.textPrimary; font.pixelSize: 15 }
                                        Keys.onReturnPressed: (event) => { if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.max(7, modalRoot.bridge.defaultFontSize - 1) }); event.accepted = true }
                                        Keys.onSpacePressed: (event) => { if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.max(7, modalRoot.bridge.defaultFontSize - 1) }); event.accepted = true }
                                        MouseArea {
                                            id: decMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.max(7, modalRoot.bridge.defaultFontSize - 1) })
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignHCenter
                                        text: (modalRoot.bridge ? modalRoot.bridge.defaultFontSize : 10) + " pt"
                                        textFormat: Text.PlainText
                                        color: modalRoot.pal.textPrimary
                                        font.family: "JetBrains Mono"
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                    }

                                    Rectangle {
                                        Layout.preferredWidth: 28
                                        Layout.fillHeight: true
                                        radius: 5
                                        activeFocusOnTab: true
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("Increase font size")
                                        color: incMouse.containsMouse ? modalRoot.pal.hoverFill : "transparent"
                                        border.color: activeFocus ? modalRoot.acc.focus_ring : "transparent"
                                        border.width: activeFocus ? 2 : 0
                                        Text { anchors.centerIn: parent; text: "+"; color: modalRoot.pal.textPrimary; font.pixelSize: 15 }
                                        Keys.onReturnPressed: (event) => { if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.min(32, modalRoot.bridge.defaultFontSize + 1) }); event.accepted = true }
                                        Keys.onSpacePressed: (event) => { if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.min(32, modalRoot.bridge.defaultFontSize + 1) }); event.accepted = true }
                                        MouseArea {
                                            id: incMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: if (modalRoot.bridge) modalRoot.applyPatch({ fontSize: Math.min(32, modalRoot.bridge.defaultFontSize + 1) })
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        text: qsTr("Window")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        SettingsRow {
                            title: qsTr("Background opacity")
                            subtitle: qsTr("Translucent window backdrop")

                            RowLayout {
                                spacing: 10

                                TinexusSlider {
                                    id: opacitySlider
                                    implicitWidth: 148
                                    from: 0.65
                                    to: 1.0
                                    stepSize: 0.01
                                    value: modalRoot.effectiveOpacity
                                    reducedMotion: modalRoot.reducedMotion
                                    onMoved: (val) => {
                                        modalRoot.draggingOpacity = true
                                        modalRoot.draftOpacity = val
                                    }
                                    onReleased: (val) => {
                                        modalRoot.draggingOpacity = false
                                        modalRoot.applyPatch({ opacity: Math.round(val * 100) / 100 })
                                    }
                                }

                                Text {
                                    Layout.preferredWidth: 38
                                    horizontalAlignment: Text.AlignRight
                                    text: Math.round(modalRoot.effectiveOpacity * 100) + "%"
                                    textFormat: Text.PlainText
                                    color: modalRoot.pal.textPrimary
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                }
                            }
                        }

                        SettingsRow {
                            title: qsTr("Inner padding")
                            subtitle: qsTr("Space around terminal text")
                            showDivider: false

                            Rectangle {
                                implicitHeight: 30
                                implicitWidth: padSegRow.implicitWidth + 6
                                radius: 8
                                color: modalRoot.pal.bgSidebar
                                border.color: modalRoot.pal.borderHairline
                                border.width: 1

                                Row {
                                    id: padSegRow
                                    anchors.centerIn: parent
                                    spacing: 2

                                    Repeater {
                                        model: modalRoot.paddingPresets
                                        delegate: Rectangle {
                                            required property var modelData
                                            readonly property bool sel: modalRoot.bridge
                                                                        && modalRoot.bridge.paddingX === modelData.x
                                                                        && modalRoot.bridge.paddingY === modelData.y
                                            width: pdLbl.implicitWidth + 20
                                            height: 24
                                            radius: 6
                                            activeFocusOnTab: true
                                            Accessible.role: Accessible.RadioButton
                                            Accessible.name: modelData.label
                                            Accessible.checked: sel
                                            color: sel
                                                   ? modalRoot.pal.bgCard
                                                   : (pdMouse.containsMouse ? modalRoot.pal.hoverFill : "transparent")
                                            border.color: activeFocus
                                                          ? modalRoot.acc.focus_ring
                                                          : (sel ? modalRoot.pal.borderHairline : "transparent")
                                            border.width: activeFocus ? 2 : (sel ? 1 : 0)

                                            Text {
                                                id: pdLbl
                                                anchors.centerIn: parent
                                                text: modelData.label
                                                textFormat: Text.PlainText
                                                color: sel ? modalRoot.pal.textPrimary : modalRoot.pal.textSecondary
                                                font.family: "Inter"
                                                font.pixelSize: Theme.sp(11)
                                                font.weight: sel ? Font.DemiBold : Font.Normal
                                            }

                                            Keys.onReturnPressed: (event) => { modalRoot.applyPatch({ paddingX: modelData.x, paddingY: modelData.y }); event.accepted = true }
                                            Keys.onSpacePressed: (event) => { modalRoot.applyPatch({ paddingX: modelData.x, paddingY: modelData.y }); event.accepted = true }

                                            MouseArea {
                                                id: pdMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                onClicked: modalRoot.applyPatch({ paddingX: modelData.x, paddingY: modelData.y })
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Page 1: Cursor & Bell ──────────────────────────────────
                ColumnLayout {
                    id: cursorCol
                    visible: modalRoot.activeTab === 1
                    width: bodyFlick.width - 40
                    x: 20
                    y: 16
                    spacing: 14

                    Text {
                        text: qsTr("Cursor")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        SettingsRow {
                            title: qsTr("Cursor shape")
                            subtitle: qsTr("Default shape for new shells")

                            Rectangle {
                                implicitHeight: 30
                                implicitWidth: csSegRow.implicitWidth + 6
                                radius: 8
                                color: modalRoot.pal.bgSidebar
                                border.color: modalRoot.pal.borderHairline
                                border.width: 1

                                Row {
                                    id: csSegRow
                                    anchors.centerIn: parent
                                    spacing: 2

                                    Repeater {
                                        model: modalRoot.cursorOptions
                                        delegate: Rectangle {
                                            required property var modelData
                                            readonly property bool sel: modalRoot.bridge && modalRoot.bridge.configCursorShape === modelData.val
                                            width: csItemRow.implicitWidth + 18
                                            height: 24
                                            radius: 6
                                            activeFocusOnTab: true
                                            Accessible.role: Accessible.RadioButton
                                            Accessible.name: modelData.label
                                            Accessible.checked: sel
                                            color: sel
                                                   ? modalRoot.pal.bgCard
                                                   : (csMouse.containsMouse ? modalRoot.pal.hoverFill : "transparent")
                                            border.color: activeFocus
                                                          ? modalRoot.acc.focus_ring
                                                          : (sel ? modalRoot.pal.borderHairline : "transparent")
                                            border.width: activeFocus ? 2 : (sel ? 1 : 0)

                                            Row {
                                                id: csItemRow
                                                anchors.centerIn: parent
                                                spacing: 5
                                                Item {
                                                    width: 7; height: 11; anchors.verticalCenter: parent.verticalCenter
                                                    Rectangle {
                                                        visible: modelData.val === "block"
                                                        anchors.fill: parent; radius: 1
                                                        color: sel ? modalRoot.acc.primary : modalRoot.pal.textSecondary
                                                    }
                                                    Rectangle {
                                                        visible: modelData.val === "underline"
                                                        height: 2; anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                                                        color: sel ? modalRoot.acc.primary : modalRoot.pal.textSecondary
                                                    }
                                                    Rectangle {
                                                        visible: modelData.val === "bar"
                                                        width: 2; anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
                                                        color: sel ? modalRoot.acc.primary : modalRoot.pal.textSecondary
                                                    }
                                                }
                                                Text {
                                                    text: modelData.label
                                                    textFormat: Text.PlainText
                                                    color: sel ? modalRoot.pal.textPrimary : modalRoot.pal.textSecondary
                                                    font.family: "Inter"
                                                    font.pixelSize: Theme.sp(11)
                                                    font.weight: sel ? Font.DemiBold : Font.Normal
                                                }
                                            }

                                            Keys.onReturnPressed: (event) => { modalRoot.applyPatch({ cursorShape: modelData.val }); event.accepted = true }
                                            Keys.onSpacePressed: (event) => { modalRoot.applyPatch({ cursorShape: modelData.val }); event.accepted = true }

                                            MouseArea {
                                                id: csMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                onClicked: modalRoot.applyPatch({ cursorShape: modelData.val })
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        SettingsRow {
                            title: qsTr("Blinking cursor")
                            subtitle: qsTr("Blink cursor while the terminal window is focused")
                            showDivider: false

                            JellySwitch {
                                checked: modalRoot.bridge ? modalRoot.bridge.configCursorBlink : true
                                accessibleName: qsTr("Blinking cursor")
                                onToggled: (nextVal) => modalRoot.applyPatch({ cursorBlink: nextVal })
                            }
                        }
                    }

                    Text {
                        text: qsTr("Alerts")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        SettingsRow {
                            title: qsTr("Visual bell")
                            subtitle: qsTr("Briefly tint the terminal on bell (BEL) signals")
                            showDivider: false

                            JellySwitch {
                                checked: modalRoot.bridge ? modalRoot.bridge.visualBell : false
                                accessibleName: qsTr("Visual bell")
                                onToggled: (nextVal) => modalRoot.applyPatch({ visualBell: nextVal })
                            }
                        }
                    }
                }

                // ── Page 2: Behavior ───────────────────────────────────────
                ColumnLayout {
                    id: behaviorCol
                    visible: modalRoot.activeTab === 2
                    width: bodyFlick.width - 40
                    x: 20
                    y: 12
                    spacing: 10

                    Text {
                        text: qsTr("History")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        SettingsRow {
                            title: qsTr("Scrollback lines")
                            subtitle: qsTr("Lines kept in memory above the screen")
                            showDivider: false

                            Rectangle {
                                implicitHeight: 30
                                implicitWidth: sbSegRow.implicitWidth + 6
                                radius: 8
                                color: modalRoot.pal.bgSidebar
                                border.color: modalRoot.pal.borderHairline
                                border.width: 1

                                Row {
                                    id: sbSegRow
                                    anchors.centerIn: parent
                                    spacing: 2

                                    Repeater {
                                        model: modalRoot.scrollPresets
                                        delegate: Rectangle {
                                            required property int modelData
                                            readonly property bool sel: modalRoot.bridge && modalRoot.bridge.scrollbackLimit === modelData
                                            width: sbLbl.implicitWidth + 14
                                            height: 24
                                            radius: 6
                                            activeFocusOnTab: true
                                            Accessible.role: Accessible.RadioButton
                                            Accessible.name: qsTr("%1 lines").arg(modelData)
                                            Accessible.checked: sel
                                            color: sel
                                                   ? modalRoot.pal.bgCard
                                                   : (sbMouse.containsMouse ? modalRoot.pal.hoverFill : "transparent")
                                            border.color: activeFocus
                                                          ? modalRoot.acc.focus_ring
                                                          : (sel ? modalRoot.pal.borderHairline : "transparent")
                                            border.width: activeFocus ? 2 : (sel ? 1 : 0)

                                            Text {
                                                id: sbLbl
                                                anchors.centerIn: parent
                                                text: (modelData / 1000) + "k"
                                                textFormat: Text.PlainText
                                                color: sel ? modalRoot.pal.textPrimary : modalRoot.pal.textSecondary
                                                font.family: "JetBrains Mono"
                                                font.pixelSize: 10
                                                font.weight: sel ? Font.DemiBold : Font.Normal
                                            }

                                            Keys.onReturnPressed: (event) => { modalRoot.applyPatch({ scrollback: modelData }); event.accepted = true }
                                            Keys.onSpacePressed: (event) => { modalRoot.applyPatch({ scrollback: modelData }); event.accepted = true }

                                            MouseArea {
                                                id: sbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                onClicked: modalRoot.applyPatch({ scrollback: modelData })
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        text: qsTr("Keyboard Shortcuts")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        Repeater {
                            model: [
                                { k: "Ctrl+Shift+T", d: qsTr("New tab in current directory") },
                                { k: "Ctrl+Shift+W", d: qsTr("Close active tab") },
                                { k: "Ctrl+Tab", d: qsTr("Cycle through tabs") },
                                { k: "Ctrl+Shift+F", d: qsTr("Search scrollback") },
                                { k: "Ctrl+Shift+C / V", d: qsTr("Copy or bracketed paste") },
                                { k: "Ctrl++ / - / 0", d: qsTr("Zoom in, out, or reset") },
                                { k: "Ctrl+Click", d: qsTr("Open link under pointer") },
                                { k: "Ctrl+,", d: qsTr("Open terminal settings") }
                            ]
                            delegate: Item {
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                implicitHeight: 33

                                RowLayout {
                                    anchors { fill: parent; leftMargin: 16; rightMargin: 16 }
                                    Text {
                                        text: modelData.d
                                        textFormat: Text.PlainText
                                        color: modalRoot.pal.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: Theme.sp(12)
                                        Layout.fillWidth: true
                                    }
                                    Rectangle {
                                        Layout.preferredHeight: 22
                                        Layout.preferredWidth: keyLbl.implicitWidth + 14
                                        radius: 5
                                        color: modalRoot.pal.bgSidebar
                                        border.color: modalRoot.pal.borderHairline
                                        border.width: 1
                                        Text {
                                            id: keyLbl
                                            anchors.centerIn: parent
                                            text: modelData.k
                                            textFormat: Text.PlainText
                                            color: modalRoot.pal.textPrimary
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 10
                                        }
                                    }
                                }

                                Rectangle {
                                    visible: index < 7
                                    anchors { left: parent.left; leftMargin: 16; right: parent.right; rightMargin: 16; bottom: parent.bottom }
                                    height: 1
                                    color: modalRoot.pal.borderSubtle
                                }
                            }
                        }
                    }
                }

                // ── Page 3: About ──────────────────────────────────────────
                ColumnLayout {
                    id: aboutCol
                    visible: modalRoot.activeTab === 3
                    width: bodyFlick.width - 40
                    x: 20
                    y: 16
                    spacing: 14

                    SettingsCard {
                        pad: 18

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14

                            Rectangle {
                                Layout.preferredWidth: 52
                                Layout.preferredHeight: 52
                                radius: 13
                                color: modalRoot.acc.selected_tint
                                border.color: modalRoot.alphaCol(modalRoot.acc.primary, 0.30)
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: ">_"
                                    color: modalRoot.acc.primary
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 19
                                    font.weight: Font.Bold
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    text: qsTr("Tinexus Terminal")
                                    color: modalRoot.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: Theme.sp(16)
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    text: qsTr("Version %1").arg(modalRoot.bridge ? modalRoot.bridge.appVersion : "0.1.0")
                                    textFormat: Text.PlainText
                                    color: modalRoot.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: Theme.sp(12)
                                }
                                Text {
                                    text: qsTr("Wayland-native terminal emulator for Tinexus Platform")
                                    color: modalRoot.pal.textDisabled
                                    font.family: "Inter"
                                    font.pixelSize: Theme.sp(11)
                                }
                            }
                        }
                    }

                    Text {
                        text: qsTr("Details")
                        color: modalRoot.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    SettingsCard {
                        SpecLine { label: qsTr("Backend"); value: "PTY (/dev/pts) + libvterm (MIT)" }
                        SpecLine { label: qsTr("UI Framework"); value: "Qt 6 / QML" }
                        SpecLine { label: qsTr("License"); value: "GPL-2.0-or-later" }
                        SpecLine {
                            label: qsTr("Config file")
                            value: modalRoot.bridge ? modalRoot.bridge.configPath : ""
                            mono: true
                            clickable: true
                            showDivider: false
                            onActivated: if (modalRoot.bridge) modalRoot.bridge.openConfigFolder()
                        }
                    }
                }
            }

            // Footer Bar
            Item {
                id: paneFooter
                height: 48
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

                ActionBtn {
                    visible: modalRoot.activeTab !== 3
                    text: qsTr("Reset Defaults")
                    anchors {
                        left: parent.left
                        leftMargin: 20
                        verticalCenter: parent.verticalCenter
                    }
                    onClicked: {
                        if (!modalRoot.bridge) return
                        if (!modalRoot.bridge.resetTerminalSettings()) {
                            modalRoot.errorMessage = qsTr("Could not reset settings in terminal.toml.")
                        } else {
                            modalRoot.errorMessage = ""
                            modalRoot.draftOpacity = modalRoot.bridge.windowOpacity
                        }
                    }
                }

                ActionBtn {
                    visible: modalRoot.activeTab === 3
                    text: qsTr("Open Config Folder")
                    anchors {
                        left: parent.left
                        leftMargin: 20
                        verticalCenter: parent.verticalCenter
                    }
                    onClicked: if (modalRoot.bridge) modalRoot.bridge.openConfigFolder()
                }

                Text {
                    visible: modalRoot.errorMessage.length > 0
                    text: modalRoot.errorMessage
                    textFormat: Text.PlainText
                    color: modalRoot.pal.error
                    font.family: "Inter"
                    font.pixelSize: Theme.sp(11)
                    elide: Text.ElideRight
                    anchors {
                        left: parent.left
                        leftMargin: 168
                        right: doneBtn.left
                        rightMargin: 12
                        verticalCenter: parent.verticalCenter
                    }
                }

                ActionBtn {
                    id: doneBtn
                    text: qsTr("Done")
                    primary: true
                    anchors {
                        right: parent.right
                        rightMargin: 20
                        verticalCenter: parent.verticalCenter
                    }
                    onClicked: modalRoot.dismiss()
                }
            }
        }
    }
}
