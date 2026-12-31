// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import "../../common/qml"

Window {
    id: root
    objectName: "aboutWindow"
    width: 800
    height: 580
    minimumWidth: 680
    minimumHeight: 460
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Windowed
    title: qsTr("About Tinexus")

    property int activeTab: 0
    property string toastText: ""

    readonly property bool isDark: (typeof bridge !== "undefined") ? bridge.darkMode : true
    readonly property var pal: Theme.palette(root.isDark)
    readonly property var acc: Theme.accent(root.isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accentPrimary: root.acc.primary
    readonly property bool reduceMotion: (typeof bridge !== "undefined") ? bridge.reducedMotion : false
    readonly property int animMs: root.reduceMotion ? 0 : 160
    readonly property bool isMaximized: root.visibility === Window.Maximized || root.visibility === Window.FullScreen

    readonly property var tabItems: [
        { label: qsTr("Overview"), name: "tabOverview" },
        { label: qsTr("Display"),  name: "tabDisplay" },
        { label: qsTr("Storage"),  name: "tabStorage" },
        { label: qsTr("Services"), name: "tabServices" },
        { label: qsTr("Support"),  name: "tabSupport" }
    ]

    function showToast(msg) {
        root.toastText = msg
        toastTimer.restart()
    }

    Timer {
        id: toastTimer
        interval: 2200
        repeat: false
        onTriggered: root.toastText = ""
    }

    Connections {
        target: (typeof bridge !== "undefined") ? bridge : null
        function onToastRequested(message) {
            root.showToast(message)
        }
    }

    component AboutCard: Rectangle {
        id: cardRoot
        radius: 12
        color: root.pal.bgCard
        border.color: root.pal.borderHairline
        border.width: 1
        default property alias content: cardInner.data
        property int cardPadding: 0
        implicitHeight: cardInner.implicitHeight + cardRoot.cardPadding * 2

        Item {
            id: cardInner
            anchors.fill: parent
            anchors.margins: cardRoot.cardPadding
        }
    }

    component SpecRow: Item {
        id: rowRoot
        property string label: ""
        property string value: ""
        property bool mono: false
        property bool showDivider: true
        implicitHeight: Math.max(Math.round(42 * Math.max(1.0, Theme.fontScale * 0.94)), rowContent.implicitHeight + 20)

        RowLayout {
            id: rowContent
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 16
                rightMargin: 16
            }
            spacing: 16

            Text {
                text: rowRoot.label
                textFormat: Text.PlainText
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(12)
                Layout.preferredWidth: Math.min(156, Math.round(rowRoot.width * 0.36))
                Layout.alignment: Qt.AlignVCenter
                wrapMode: Text.WordWrap
            }

            Text {
                text: rowRoot.value.length > 0 ? rowRoot.value : qsTr("Unknown")
                textFormat: Text.PlainText
                color: root.pal.textPrimary
                font.pixelSize: Theme.sp(12)
                font.weight: Font.Medium
                font.family: rowRoot.mono ? "monospace" : "Inter"
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }
        }

        Rectangle {
            anchors {
                left: parent.left
                leftMargin: 16
                right: parent.right
                rightMargin: 16
                bottom: parent.bottom
            }
            height: 1
            color: root.pal.borderSubtle
            visible: rowRoot.showDivider
        }
    }

    component CompactSpecRow: RowLayout {
        id: compactRowRoot
        property string label: ""
        property string value: ""
        property bool mono: false

        spacing: 14
        Layout.fillWidth: true

        Text {
            text: compactRowRoot.label
            textFormat: Text.PlainText
            color: root.pal.textPrimary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.preferredWidth: 96
            Layout.alignment: Qt.AlignTop
        }

        Text {
            text: compactRowRoot.value.length > 0 ? compactRowRoot.value : qsTr("Unknown")
            textFormat: Text.PlainText
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.family: compactRowRoot.mono ? "monospace" : "Inter"
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 2
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
        }
    }

    component ExternalLinkIcon: Shape {
        id: extIcon
        property color strokeColor: root.pal.textSecondary
        width: 13
        height: 13
        preferredRendererType: Shape.CurveRenderer
        Accessible.ignored: true

        ShapePath {
            strokeColor: extIcon.strokeColor
            strokeWidth: 1.35
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            // Open rounded square (bottom-left box)
            startX: 5.5; startY: 3.0
            PathLine { x: 2.5; y: 3.0 }
            PathLine { x: 2.5; y: 10.5 }
            PathLine { x: 10.0; y: 10.5 }
            PathLine { x: 10.0; y: 7.5 }
        }

        ShapePath {
            strokeColor: extIcon.strokeColor
            strokeWidth: 1.35
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            // Diagonal arrow out to top-right
            startX: 6.2; startY: 6.8
            PathLine { x: 11.0; y: 2.0 }
        }

        ShapePath {
            strokeColor: extIcon.strokeColor
            strokeWidth: 1.35
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            startX: 7.6; startY: 2.0
            PathLine { x: 11.0; y: 2.0 }
            PathLine { x: 11.0; y: 5.4 }
        }
    }

    component SupportLinkRow: Rectangle {
        id: linkRowRoot
        property string label: ""
        property string subtitle: ""
        property string target: ""
        property bool isFirst: false
        property bool isLast: false
        property bool showDivider: true

        readonly property bool isClickable: linkRowRoot.target.length > 0
        implicitHeight: Math.max(54, linkContent.implicitHeight + 18)
        radius: 0
        color: "transparent"
        activeFocusOnTab: linkRowRoot.isClickable
        Accessible.role: linkRowRoot.isClickable ? Accessible.Link : Accessible.StaticText
        Accessible.name: linkRowRoot.label + (linkRowRoot.subtitle.length > 0 ? (", " + linkRowRoot.subtitle) : "")

        // Inset rounded hover fill so it never bleeds past AboutCard rounded corners
        Rectangle {
            anchors {
                fill: parent
                leftMargin: 6
                rightMargin: 6
                topMargin: 3
                bottomMargin: 4
            }
            radius: 8
            visible: linkRowRoot.isClickable && (linkMouse.pressed || linkMouse.containsMouse || linkRowRoot.activeFocus)
            color: linkMouse.pressed ? root.pal.pressedFill : root.pal.hoverFill
            border.color: linkRowRoot.activeFocus ? root.acc.focus_ring : "transparent"
            border.width: linkRowRoot.activeFocus ? 1.5 : 0
        }

        Keys.onReturnPressed: (event) => {
            if (linkRowRoot.isClickable && typeof bridge !== "undefined") bridge.openSupportLink(linkRowRoot.target)
            event.accepted = true
        }
        Keys.onEnterPressed: (event) => {
            if (linkRowRoot.isClickable && typeof bridge !== "undefined") bridge.openSupportLink(linkRowRoot.target)
            event.accepted = true
        }
        Keys.onSpacePressed: (event) => {
            if (linkRowRoot.isClickable && typeof bridge !== "undefined") bridge.openSupportLink(linkRowRoot.target)
            event.accepted = true
        }

        RowLayout {
            id: linkContent
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 16
                rightMargin: 16
            }
            spacing: 12

            ColumnLayout {
                spacing: 3
                Layout.fillWidth: true

                Text {
                    text: linkRowRoot.label
                    textFormat: Text.PlainText
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.Medium
                    Layout.fillWidth: true
                }

                Text {
                    visible: linkRowRoot.subtitle.length > 0
                    text: linkRowRoot.subtitle
                    textFormat: Text.PlainText
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(11)
                    font.family: linkRowRoot.isClickable ? "monospace" : "Inter"
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }

            ExternalLinkIcon {
                visible: linkRowRoot.isClickable
                strokeColor: (linkMouse.containsMouse || linkRowRoot.activeFocus)
                             ? root.accentPrimary
                             : root.pal.textSecondary
                Layout.alignment: Qt.AlignVCenter
            }
        }

        Rectangle {
            anchors {
                left: parent.left
                leftMargin: 16
                right: parent.right
                rightMargin: 16
                bottom: parent.bottom
            }
            height: 1
            color: root.pal.borderSubtle
            visible: linkRowRoot.showDivider
        }

        MouseArea {
            id: linkMouse
            anchors.fill: parent
            enabled: linkRowRoot.isClickable
            hoverEnabled: linkRowRoot.isClickable
            cursorShape: linkRowRoot.isClickable ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: {
                if (typeof bridge !== "undefined") {
                    bridge.openSupportLink(linkRowRoot.target)
                }
            }
        }
    }

    component SectionHeader: RowLayout {
        id: hdrRoot
        property string title: ""
        property string actionText: ""
        property string actionIcon: "edit-copy-symbolic"
        property string actionObjectName: ""
        signal actionClicked()

        spacing: 8
        Layout.fillWidth: true
        Layout.leftMargin: 2
        Layout.rightMargin: 0
        Layout.bottomMargin: -2

        Text {
            text: hdrRoot.title
            textFormat: Text.PlainText
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
        }

        ActionButton {
            visible: hdrRoot.actionText.length > 0
            objectName: hdrRoot.actionObjectName
            text: hdrRoot.actionText
            iconName: hdrRoot.actionIcon
            compact: true
            onClicked: hdrRoot.actionClicked()
        }
    }

    component ActionButton: Rectangle {
        id: btnRoot
        property string text: ""
        property string iconName: ""
        property bool primary: false
        property bool compact: false
        signal clicked()

        readonly property color fgColor: btnRoot.primary ? root.acc.btn_text : root.pal.textPrimary
        implicitWidth: Math.max(btnRoot.compact ? 56 : 84, btnRow.implicitWidth + (btnRoot.compact ? 16 : 22))
        implicitHeight: Math.round((btnRoot.compact ? 25 : 30) * Math.max(1.0, Theme.fontScale * 0.92))
        radius: 7
        activeFocusOnTab: btnRoot.enabled
        Accessible.role: Accessible.Button
        Accessible.name: btnRoot.text

        color: {
            if (!btnRoot.enabled) return root.pal.bgSidebar
            if (btnArea.pressed) return btnRoot.primary ? root.acc.pressed : root.pal.pressedFill
            if (btnArea.containsMouse) return btnRoot.primary ? root.acc.hover : root.pal.hoverFill
            return btnRoot.primary ? root.acc.primary : root.pal.bgCard
        }
        border.color: btnRoot.activeFocus
                      ? root.acc.focus_ring
                      : (btnRoot.primary ? root.acc.primary : root.pal.borderHairline)
        border.width: btnRoot.activeFocus ? 2 : 1
        opacity: btnRoot.enabled ? 1.0 : 0.52

        Behavior on color {
            enabled: !root.reduceMotion
            ColorAnimation { duration: 100; easing.type: Easing.OutCubic }
        }

        Keys.onReturnPressed: (event) => { if (btnRoot.enabled) btnRoot.clicked(); event.accepted = true }
        Keys.onEnterPressed: (event) => { if (btnRoot.enabled) btnRoot.clicked(); event.accepted = true }
        Keys.onSpacePressed: (event) => { if (btnRoot.enabled) btnRoot.clicked(); event.accepted = true }

        Row {
            id: btnRow
            anchors.centerIn: parent
            spacing: 5

            Image {
                visible: btnRoot.iconName.length > 0
                width: btnRoot.compact ? 12 : 13
                height: btnRoot.compact ? 12 : 13
                sourceSize: Qt.size(26, 26)
                fillMode: Image.PreserveAspectFit
                anchors.verticalCenter: parent.verticalCenter
                source: btnRoot.iconName.length > 0
                        ? ("image://tinexus/" + btnRoot.iconName + "?color=" + encodeURIComponent(btnRoot.fgColor))
                        : ""
                Accessible.ignored: true
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: btnRoot.text
                textFormat: Text.PlainText
                color: btnRoot.fgColor
                font.pixelSize: Theme.sp(btnRoot.compact ? 11 : 12)
                font.weight: btnRoot.primary ? Font.DemiBold : Font.Medium
            }
        }

        MouseArea {
            id: btnArea
            anchors.fill: parent
            hoverEnabled: btnRoot.enabled
            cursorShape: btnRoot.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: if (btnRoot.enabled) btnRoot.clicked()
        }
    }

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: root.isMaximized
        fillColor: root.pal.bgCanvas
        borderColor: root.pal.borderHairline
        borderWidth: root.isMaximized ? 0 : 1

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ── Top Window Bar with Compact Inset Segmented Tabs ───────────
            Rectangle {
                id: headerBar
                color: root.isDark ? "#22211E" : root.pal.bgSidebar
                z: 10
                Layout.fillWidth: true
                Layout.preferredHeight: Math.round(52 * Math.max(1.0, Theme.fontScale * 0.92))

                MouseArea {
                    anchors.fill: parent
                    onPressed: root.startSystemMove()
                }

                RowLayout {
                    anchors {
                        fill: parent
                        leftMargin: 14
                        rightMargin: 12
                    }
                    spacing: 10

                    Image {
                        sourceSize: Qt.size(40, 40)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        source: "image://tinexus/tinexus-logo"
                        Accessible.ignored: true
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: qsTr("About Tinexus")
                        textFormat: Text.PlainText
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(13)
                        font.weight: Font.DemiBold
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Item { Layout.fillWidth: true }

                    // Compact inset segmented tab control
                    Rectangle {
                        id: tabTrack
                        radius: 8
                        color: root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.06)
                        border.color: root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.07)
                        border.width: 1
                        Layout.preferredWidth: tabRow.implicitWidth + 6
                        Layout.preferredHeight: Math.round(32 * Math.max(1.0, Theme.fontScale * 0.92))
                        Layout.alignment: Qt.AlignVCenter

                        Row {
                            id: tabRow
                            anchors.centerIn: parent
                            spacing: 2

                            Repeater {
                                model: root.tabItems

                                Item {
                                    id: tabBtn
                                    required property var modelData
                                    required property int index

                                    readonly property bool selected: root.activeTab === tabBtn.index
                                    width: Math.max(60, tabLbl.implicitWidth + 20)
                                    height: tabTrack.height - 6
                                    objectName: tabBtn.modelData.name
                                    activeFocusOnTab: true
                                    Accessible.role: Accessible.PageTab
                                    Accessible.name: tabBtn.modelData.label

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 6
                                        color: tabBtn.selected
                                               ? (root.isDark ? "#38383C" : "#FFFFFF")
                                               : (tabArea.containsMouse
                                                  ? (root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05))
                                                  : "transparent")
                                        border.color: tabBtn.activeFocus
                                                      ? root.acc.focus_ring
                                                      : (tabBtn.selected
                                                         ? (root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.09))
                                                         : "transparent")
                                        border.width: tabBtn.activeFocus ? 2 : (tabBtn.selected ? 1 : 0)

                                        Behavior on color {
                                            enabled: !root.reduceMotion
                                            ColorAnimation { duration: 120; easing.type: Easing.OutCubic }
                                        }
                                    }

                                    Text {
                                        id: tabLbl
                                        anchors.centerIn: parent
                                        text: tabBtn.modelData.label
                                        textFormat: Text.PlainText
                                        color: tabBtn.selected ? root.pal.textPrimary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                        font.weight: tabBtn.selected ? Font.DemiBold : Font.Medium
                                    }

                                    Keys.onReturnPressed: (event) => { root.activeTab = tabBtn.index; event.accepted = true }
                                    Keys.onEnterPressed: (event) => { root.activeTab = tabBtn.index; event.accepted = true }
                                    Keys.onSpacePressed: (event) => { root.activeTab = tabBtn.index; event.accepted = true }
                                    Keys.onRightPressed: (event) => {
                                        root.activeTab = (tabBtn.index + 1) % root.tabItems.length
                                        event.accepted = true
                                    }
                                    Keys.onLeftPressed: (event) => {
                                        root.activeTab = (tabBtn.index + root.tabItems.length - 1) % root.tabItems.length
                                        event.accepted = true
                                    }

                                    MouseArea {
                                        id: tabArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.activeTab = tabBtn.index
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        id: refreshHeaderBtn
                        objectName: "aboutRefreshBtn"
                        radius: 6
                        color: refreshHeaderArea.containsMouse ? root.pal.hoverFill : "transparent"
                        border.color: refreshHeaderBtn.activeFocus ? root.acc.focus_ring : "transparent"
                        border.width: refreshHeaderBtn.activeFocus ? 2 : 0
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Refresh dynamic system info")
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        Layout.alignment: Qt.AlignVCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            sourceSize: Qt.size(28, 28)
                            fillMode: Image.PreserveAspectFit
                            source: "image://tinexus/view-refresh-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                            Accessible.ignored: true
                        }

                        Keys.onReturnPressed: (event) => { if (typeof bridge !== "undefined") bridge.refreshDynamic(); event.accepted = true }
                        Keys.onSpacePressed: (event) => { if (typeof bridge !== "undefined") bridge.refreshDynamic(); event.accepted = true }

                        MouseArea {
                            id: refreshHeaderArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.refreshDynamic()
                        }
                    }

                    WindowControls {
                        targetWindow: root
                        isDark: root.isDark
                        accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                        Layout.alignment: Qt.AlignVCenter
                    }
                }

                Rectangle {
                    anchors {
                        left: parent.left
                        right: parent.right
                        bottom: parent.bottom
                    }
                    height: 1
                    color: root.pal.borderHairline
                }
            }

            // ── Main Area: Persistent Branding Sidebar + Tab Content ──────
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Persistent Left Branding Sidebar (visible on every tab)
                Rectangle {
                    id: brandSidebar
                    objectName: "brandSidebar"
                    color: root.pal.bgSidebar
                    Layout.preferredWidth: 224
                    Layout.fillHeight: true

                    // Vertical separator
                    Rectangle {
                        anchors {
                            top: parent.top
                            bottom: parent.bottom
                            right: parent.right
                        }
                        width: 1
                        color: root.pal.borderHairline
                    }

                    Column {
                        anchors {
                            centerIn: parent
                            verticalCenterOffset: -10
                        }
                        width: parent.width - 28
                        spacing: 10

                        // Circular Tinexus Emblem Disc
                        Item {
                            width: 158
                            height: 158
                            anchors.horizontalCenter: parent.horizontalCenter

                            Rectangle {
                                anchors.centerIn: parent
                                width: 156
                                height: 156
                                radius: 78
                                color: Qt.rgba(root.accentPrimary.r, root.accentPrimary.g, root.accentPrimary.b, root.isDark ? 0.11 : 0.08)
                                Accessible.ignored: true
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 138
                                height: 138
                                radius: 69
                                color: root.isDark ? "#282724" : "#FFFFFF"
                                border.color: Qt.rgba(root.accentPrimary.r, root.accentPrimary.g, root.accentPrimary.b, root.isDark ? 0.36 : 0.28)
                                border.width: 2

                                Image {
                                    anchors.centerIn: parent
                                    width: 84
                                    height: 84
                                    sourceSize: Qt.size(168, 168)
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    source: "image://tinexus/tinexus-logo"
                                    Accessible.ignored: true
                                }
                            }
                        }

                        Image {
                            width: 158
                            height: 34
                            sourceSize: Qt.size(316, 68)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            source: root.isDark
                                    ? "image://tinexus/tinexus-wordmark-dark"
                                    : "image://tinexus/tinexus-wordmark-light"
                            anchors.horizontalCenter: parent.horizontalCenter
                            Accessible.name: qsTr("Tinexus OS")
                        }

                        Text {
                            width: parent.width
                            text: (typeof bridge !== "undefined") ? bridge.osTitle : qsTr("Tinexus OS")
                            textFormat: Text.PlainText
                            color: root.accentPrimary
                            font.pixelSize: Theme.sp(12)
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }

                        Text {
                            width: parent.width
                            visible: (typeof bridge !== "undefined") && bridge.baseSystem.length > 0 && bridge.baseSystem !== "Unknown"
                            text: (typeof bridge !== "undefined") ? qsTr("Built on %1").arg(bridge.baseSystem) : ""
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(10)
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }

                        Text {
                            width: parent.width
                            text: (typeof bridge !== "undefined") ? bridge.releaseSummary : qsTr("Unknown")
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(10)
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }

                        ActionButton {
                            objectName: "copyVersionBtn"
                            text: qsTr("Copy Version")
                            iconName: "edit-copy-symbolic"
                            compact: true
                            anchors.horizontalCenter: parent.horizontalCenter
                            onClicked: if (typeof bridge !== "undefined") bridge.copyVersionString()
                        }
                    }
                }

                // Right Column: Tab Content Area (every tab scrollable)
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // TAB 0: OVERVIEW
                    ScrollView {
                        id: overviewScroll
                        objectName: "overviewScroll"
                        anchors.fill: parent
                        clip: true
                        contentWidth: availableWidth
                        visible: root.activeTab === 0
                        opacity: root.activeTab === 0 ? 1.0 : 0.0
                        Behavior on opacity {
                            enabled: !root.reduceMotion
                            NumberAnimation { duration: root.animMs; easing.type: Easing.OutCubic }
                        }

                        ColumnLayout {
                            width: Math.max(260, Math.min(overviewScroll.availableWidth - 48, 560))
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 10

                            // Clean Quick Summary Header + Essential Specs + Actions
                            ColumnLayout {
                                spacing: 0
                                Layout.fillWidth: true
                                Layout.topMargin: 22
                                Layout.bottomMargin: 4

                                RowLayout {
                                    spacing: 12
                                    Layout.fillWidth: true
                                    Layout.bottomMargin: 14

                                    Text {
                                        text: (typeof bridge !== "undefined") ? bridge.hardwareModel : qsTr("Unknown")
                                        textFormat: Text.PlainText
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(16)
                                        font.weight: Font.Bold
                                        wrapMode: Text.Wrap
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ActionButton {
                                        objectName: "copyHardwareBtn"
                                        text: qsTr("Copy")
                                        iconName: "edit-copy-symbolic"
                                        compact: true
                                        Layout.alignment: Qt.AlignVCenter
                                        onClicked: if (typeof bridge !== "undefined") bridge.copyHardwareDetails()
                                    }
                                }

                                ColumnLayout {
                                    spacing: 7
                                    Layout.fillWidth: true

                                    CompactSpecRow { label: qsTr("Device Name"); value: (typeof bridge !== "undefined") ? bridge.deviceHostname : "" }
                                    CompactSpecRow { label: qsTr("Kernel"); value: (typeof bridge !== "undefined") ? bridge.kernelVersion : ""; mono: true }
                                    CompactSpecRow { label: qsTr("Processor"); value: (typeof bridge !== "undefined") ? bridge.cpuDisplayName : "" }
                                    CompactSpecRow { label: qsTr("Memory"); value: (typeof bridge !== "undefined") ? bridge.memInfo : "" }
                                    CompactSpecRow { label: qsTr("Graphics"); value: (typeof bridge !== "undefined") ? bridge.graphicsInfo : "" }
                                    CompactSpecRow { label: qsTr("Display"); value: (typeof bridge !== "undefined") ? bridge.displaySummary : "" }
                                    CompactSpecRow { label: qsTr("Storage"); value: (typeof bridge !== "undefined") ? bridge.storageSummary : "" }
                                }

                                RowLayout {
                                    spacing: 8
                                    Layout.fillWidth: true
                                    Layout.topMargin: 18

                                    ActionButton {
                                        objectName: "systemReportBtn"
                                        text: qsTr("System Monitor…")
                                        primary: true
                                        onClicked: if (typeof bridge !== "undefined") bridge.launchSystemReport()
                                    }

                                    ActionButton {
                                        objectName: "softwareUpdateBtn"
                                        text: qsTr("Software Update…")
                                        onClicked: if (typeof bridge !== "undefined") bridge.launchSoftwareUpdate()
                                    }

                                    ActionButton {
                                        objectName: "copyReportBtn"
                                        text: qsTr("Copy Report")
                                        iconName: "edit-copy-symbolic"
                                        onClicked: if (typeof bridge !== "undefined") bridge.copySystemReport()
                                    }
                                }
                            }

                            // Subtle divider leading to non-repeated platform & CPU details
                            Rectangle {
                                height: 1
                                color: root.pal.borderHairline
                                Layout.fillWidth: true
                                Layout.topMargin: 14
                                Layout.bottomMargin: 8
                            }

                            SectionHeader { title: qsTr("System Details") }

                            AboutCard {
                                Layout.fillWidth: true
                                implicitHeight: sysCol.implicitHeight

                                ColumnLayout {
                                    id: sysCol
                                    anchors.fill: parent
                                    spacing: 0

                                    SpecRow { Layout.fillWidth: true; label: qsTr("OS Type"); value: (typeof bridge !== "undefined") ? (bridge.osType + " (" + bridge.osArch + ")") : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Windowing System"); value: (typeof bridge !== "undefined") ? bridge.windowingSystem : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Compositor"); value: (typeof bridge !== "undefined") ? bridge.compositorInfo : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Virtualization"); value: (typeof bridge !== "undefined") ? bridge.virtualization : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("License"); value: (typeof bridge !== "undefined") ? bridge.licenseSummary : ""; showDivider: false }
                                }
                            }

                            SectionHeader {
                                title: qsTr("Processor Details")
                                actionText: qsTr("Copy")
                                actionObjectName: "copyProcessorBtn"
                                Layout.topMargin: 10
                                onActionClicked: if (typeof bridge !== "undefined") bridge.copyProcessorDetails()
                            }

                            AboutCard {
                                Layout.fillWidth: true
                                implicitHeight: cpuCol.implicitHeight

                                ColumnLayout {
                                    id: cpuCol
                                    anchors.fill: parent
                                    spacing: 0

                                    SpecRow { Layout.fillWidth: true; label: qsTr("Cores & Threads"); value: (typeof bridge !== "undefined") ? bridge.cpuTopologyText : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Frequency"); value: (typeof bridge !== "undefined") ? bridge.cpuFrequencyText : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Cache"); value: (typeof bridge !== "undefined") ? bridge.cpuCacheText : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Family / Stepping"); value: (typeof bridge !== "undefined") ? bridge.cpuSteppingText : "" }
                                    SpecRow { Layout.fillWidth: true; label: qsTr("Microcode"); value: (typeof bridge !== "undefined") ? bridge.cpuMicrocodeText : ""; mono: true; showDivider: false }
                                }
                            }

                            Item { Layout.preferredHeight: 24 }
                    }
                }

                // TAB 1: DISPLAY
                ScrollView {
                    id: displayScroll
                    anchors.fill: parent
                    clip: true
                    contentWidth: availableWidth
                    visible: root.activeTab === 1
                    opacity: root.activeTab === 1 ? 1.0 : 0.0
                    Behavior on opacity {
                        enabled: !root.reduceMotion
                        NumberAnimation { duration: root.animMs; easing.type: Easing.OutCubic }
                    }

                    ColumnLayout {
                        width: Math.max(260, Math.min(displayScroll.availableWidth - 48, 560))
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Item { Layout.preferredHeight: 10 }

                        AboutCard {
                            cardPadding: 16
                            implicitHeight: dispHeroRow.implicitHeight + 32
                            Layout.fillWidth: true

                            RowLayout {
                                id: dispHeroRow
                                anchors.fill: parent
                                spacing: 14

                                Rectangle {
                                    radius: 10
                                    color: root.acc.selected_tint
                                    border.color: Qt.rgba(root.accentPrimary.r, root.accentPrimary.g, root.accentPrimary.b, 0.35)
                                    border.width: 1
                                    Layout.preferredWidth: 46
                                    Layout.preferredHeight: 46

                                    Image {
                                        anchors.centerIn: parent
                                        width: 24
                                        height: 24
                                        sourceSize: Qt.size(48, 48)
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://tinexus/video-display-symbolic?color=" + encodeURIComponent(root.acc.primary)
                                        Accessible.ignored: true
                                    }
                                }

                                ColumnLayout {
                                    spacing: 2
                                    Layout.fillWidth: true

                                    Text {
                                        text: (typeof bridge !== "undefined") ? bridge.displayName : qsTr("Unknown")
                                        textFormat: Text.PlainText
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(15)
                                        font.weight: Font.DemiBold
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: (typeof bridge !== "undefined") ? bridge.displaySummary : qsTr("Unknown")
                                        textFormat: Text.PlainText
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }

                        SectionHeader {
                            title: qsTr("Display & Graphics")
                            actionText: qsTr("Copy")
                            actionObjectName: "copyDisplayBtn"
                            Layout.topMargin: 10
                            onActionClicked: if (typeof bridge !== "undefined") bridge.copyDisplayDetails()
                        }

                        AboutCard {
                            Layout.fillWidth: true
                            implicitHeight: dispSpecsCol.implicitHeight

                            ColumnLayout {
                                id: dispSpecsCol
                                anchors.fill: parent
                                spacing: 0

                                SpecRow { Layout.fillWidth: true; label: qsTr("Connector"); value: (typeof bridge !== "undefined") ? bridge.displayName : ""; mono: true }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Resolution"); value: (typeof bridge !== "undefined") ? bridge.displayResolution : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Refresh Rate"); value: (typeof bridge !== "undefined") ? bridge.displayRefreshRate : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Display Scale"); value: (typeof bridge !== "undefined") ? bridge.displayScale : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Graphics"); value: (typeof bridge !== "undefined") ? bridge.graphicsInfo : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Renderer"); value: (typeof bridge !== "undefined") ? bridge.displayRenderer : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Compositor"); value: (typeof bridge !== "undefined") ? bridge.compositorInfo : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Windowing System"); value: (typeof bridge !== "undefined") ? bridge.windowingSystem : ""; showDivider: false }
                            }
                        }

                        Item { Layout.preferredHeight: 16 }
                    }
                }

                // TAB 2: STORAGE (Single honest Used vs Free bar)
                ScrollView {
                    id: storageScroll
                    anchors.fill: parent
                    clip: true
                    contentWidth: availableWidth
                    visible: root.activeTab === 2
                    opacity: root.activeTab === 2 ? 1.0 : 0.0
                    Behavior on opacity {
                        enabled: !root.reduceMotion
                        NumberAnimation { duration: root.animMs; easing.type: Easing.OutCubic }
                    }

                    ColumnLayout {
                        width: Math.max(260, Math.min(storageScroll.availableWidth - 48, 560))
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Item { Layout.preferredHeight: 10 }

                        AboutCard {
                            cardPadding: 16
                            implicitHeight: storHeroCol.implicitHeight + 32
                            Layout.fillWidth: true

                            ColumnLayout {
                                id: storHeroCol
                                anchors.fill: parent
                                spacing: 10

                                RowLayout {
                                    Layout.fillWidth: true

                                    Text {
                                        text: qsTr("Root Filesystem (/)")
                                        textFormat: Text.PlainText
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(14)
                                        font.weight: Font.DemiBold
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: (typeof bridge !== "undefined") ? bridge.storageSummary : qsTr("Unknown")
                                        textFormat: Text.PlainText
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                    }
                                }

                                // Single honest Used / Available bar
                                Rectangle {
                                    id: storageBarTrack
                                    radius: 6
                                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.08)
                                    border.color: root.pal.borderHairline
                                    border.width: 1
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 16

                                    Rectangle {
                                        x: 1
                                        y: 1
                                        height: parent.height - 2
                                        width: (typeof bridge !== "undefined")
                                               ? Math.max(0, Math.round((parent.width - 2) * Math.min(1.0, Math.max(0.0, bridge.storageUsedPct))))
                                               : 0
                                        radius: 5
                                        color: (typeof bridge !== "undefined" && bridge.storageUsedPercent >= 90)
                                               ? root.pal.error
                                               : root.acc.primary

                                        Behavior on width {
                                            enabled: !root.reduceMotion
                                            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                                        }
                                    }
                                }

                                RowLayout {
                                    spacing: 18

                                    Row {
                                        spacing: 6
                                        Rectangle {
                                            width: 9
                                            height: 9
                                            radius: 4.5
                                            color: (typeof bridge !== "undefined" && bridge.storageUsedPercent >= 90)
                                                   ? root.pal.error
                                                   : root.acc.primary
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        Text {
                                            text: qsTr("Used: %1").arg((typeof bridge !== "undefined") ? bridge.storageUsedText : qsTr("Unknown"))
                                            textFormat: Text.PlainText
                                            color: root.pal.textPrimary
                                            font.pixelSize: Theme.sp(11)
                                        }
                                    }

                                    Row {
                                        spacing: 6
                                        Rectangle {
                                            width: 9
                                            height: 9
                                            radius: 4.5
                                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.24) : Qt.rgba(0, 0, 0, 0.22)
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                        Text {
                                            text: qsTr("Available: %1").arg((typeof bridge !== "undefined") ? bridge.storageFreeText : qsTr("Unknown"))
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(11)
                                        }
                                    }
                                }
                            }
                        }

                        SectionHeader {
                            title: qsTr("Volume Details")
                            actionText: qsTr("Copy")
                            actionObjectName: "copyStorageBtn"
                            Layout.topMargin: 10
                            onActionClicked: if (typeof bridge !== "undefined") bridge.copyStorageDetails()
                        }

                        AboutCard {
                            Layout.fillWidth: true
                            implicitHeight: storSpecsCol.implicitHeight

                            ColumnLayout {
                                id: storSpecsCol
                                anchors.fill: parent
                                spacing: 0

                                SpecRow { Layout.fillWidth: true; label: qsTr("Mount Point"); value: (typeof bridge !== "undefined") ? bridge.storageMount : "/"; mono: true }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Device"); value: (typeof bridge !== "undefined") ? bridge.storageDevice : ""; mono: true }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Filesystem"); value: (typeof bridge !== "undefined") ? bridge.storageFsType : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Capacity"); value: (typeof bridge !== "undefined") ? bridge.storageTotalText : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Used"); value: (typeof bridge !== "undefined") ? bridge.storageUsedText : "" }
                                SpecRow { Layout.fillWidth: true; label: qsTr("Available"); value: (typeof bridge !== "undefined") ? bridge.storageFreeText : ""; showDivider: false }
                            }
                        }

                        Item { Layout.preferredHeight: 16 }
                    }
                }

                // TAB 3: SERVICES
                ScrollView {
                    id: servicesScroll
                    anchors.fill: parent
                    clip: true
                    contentWidth: availableWidth
                    visible: root.activeTab === 3
                    opacity: root.activeTab === 3 ? 1.0 : 0.0
                    Behavior on opacity {
                        enabled: !root.reduceMotion
                        NumberAnimation { duration: root.animMs; easing.type: Easing.OutCubic }
                    }

                    ColumnLayout {
                        width: Math.max(260, Math.min(servicesScroll.availableWidth - 48, 560))
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Item { Layout.preferredHeight: 10 }

                        SectionHeader {
                            title: qsTr("Platform Services")
                            actionText: qsTr("Refresh")
                            actionIcon: "view-refresh-symbolic"
                            actionObjectName: "servicesRefreshBtn"
                            onActionClicked: if (typeof bridge !== "undefined") bridge.refreshDynamic()
                        }

                        Text {
                            readonly property int activeCnt: (typeof bridge !== "undefined") ? bridge.activeServicesCount : 0
                            readonly property int totalCnt: (typeof bridge !== "undefined") ? bridge.totalServicesCount : 0
                            readonly property int standbyCnt: Math.max(0, totalCnt - activeCnt)
                            text: standbyCnt > 0
                                  ? qsTr("%1 running, %2 standby").arg(activeCnt).arg(standbyCnt)
                                  : qsTr("%1 running").arg(activeCnt)
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            Layout.fillWidth: true
                            Layout.leftMargin: 2
                            Layout.topMargin: -4
                            Layout.bottomMargin: 2
                        }

                        AboutCard {
                            Layout.fillWidth: true
                            implicitHeight: svcCol.implicitHeight

                            ColumnLayout {
                                id: svcCol
                                anchors.fill: parent
                                spacing: 0

                                // Quiet table header row
                                Item {
                                    visible: (typeof bridge !== "undefined") && bridge.services.length > 0
                                    implicitHeight: 30
                                    Layout.fillWidth: true

                                    RowLayout {
                                        anchors {
                                            left: parent.left
                                            right: parent.right
                                            verticalCenter: parent.verticalCenter
                                            leftMargin: 16
                                            rightMargin: 16
                                        }
                                        spacing: 12

                                        Text {
                                            text: qsTr("Service")
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(11)
                                            font.weight: Font.Medium
                                            Layout.fillWidth: true
                                            Layout.leftMargin: 18
                                        }

                                        Text {
                                            text: qsTr("PID")
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(11)
                                            font.weight: Font.Medium
                                            horizontalAlignment: Text.AlignRight
                                            Layout.preferredWidth: 64
                                        }

                                        Text {
                                            text: qsTr("Status")
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(11)
                                            font.weight: Font.Medium
                                            horizontalAlignment: Text.AlignRight
                                            Layout.preferredWidth: 62
                                        }
                                    }

                                    Rectangle {
                                        anchors {
                                            left: parent.left
                                            leftMargin: 16
                                            right: parent.right
                                            rightMargin: 16
                                            bottom: parent.bottom
                                        }
                                        height: 1
                                        color: root.pal.borderHairline
                                    }
                                }

                                Text {
                                    visible: (typeof bridge === "undefined") || bridge.services.length === 0
                                    text: (typeof bridge !== "undefined" && bridge.isLoading)
                                          ? qsTr("Loading services…")
                                          : qsTr("No service data available.")
                                    textFormat: Text.PlainText
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(12)
                                    Layout.margins: 16
                                }

                                Repeater {
                                    model: (typeof bridge !== "undefined") ? bridge.services : []

                                    Item {
                                        id: svcRow
                                        required property var modelData
                                        required property int index
                                        implicitHeight: Math.max(Math.round(48 * Math.max(1.0, Theme.fontScale * 0.94)), svcRowLayout.implicitHeight + 16)
                                        Layout.fillWidth: true

                                        RowLayout {
                                            id: svcRowLayout
                                            anchors {
                                                left: parent.left
                                                right: parent.right
                                                verticalCenter: parent.verticalCenter
                                                leftMargin: 16
                                                rightMargin: 16
                                            }
                                            spacing: 12

                                            Rectangle {
                                                radius: 3.5
                                                color: svcRow.modelData.active
                                                       ? (root.isDark ? "#5CA978" : "#2F7D4E")
                                                       : "transparent"
                                                border.color: svcRow.modelData.active
                                                              ? "transparent"
                                                              : root.pal.textDisabled
                                                border.width: svcRow.modelData.active ? 0 : 1.25
                                                Layout.preferredWidth: 7
                                                Layout.preferredHeight: 7
                                                Layout.alignment: Qt.AlignVCenter
                                            }

                                            ColumnLayout {
                                                spacing: 2
                                                Layout.fillWidth: true

                                                Text {
                                                    text: svcRow.modelData.name
                                                    textFormat: Text.PlainText
                                                    color: svcRow.modelData.active ? root.pal.textPrimary : root.pal.textSecondary
                                                    font.pixelSize: Theme.sp(12)
                                                    font.weight: Font.Medium
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                }

                                                Text {
                                                    text: svcRow.modelData.role
                                                    textFormat: Text.PlainText
                                                    color: root.pal.textSecondary
                                                    font.pixelSize: Theme.sp(11)
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            Text {
                                                text: svcRow.modelData.pidText
                                                textFormat: Text.PlainText
                                                color: root.pal.textSecondary
                                                font.pixelSize: Theme.sp(11)
                                                font.family: "monospace"
                                                horizontalAlignment: Text.AlignRight
                                                Layout.preferredWidth: 64
                                                Layout.alignment: Qt.AlignVCenter
                                            }

                                            Text {
                                                text: svcRow.modelData.status
                                                textFormat: Text.PlainText
                                                color: svcRow.modelData.active
                                                       ? (root.isDark ? "#7AC093" : "#2F7D4E")
                                                       : root.pal.textDisabled
                                                font.pixelSize: Theme.sp(11)
                                                font.weight: Font.Medium
                                                horizontalAlignment: Text.AlignRight
                                                Layout.preferredWidth: 62
                                                Layout.alignment: Qt.AlignVCenter
                                            }
                                        }

                                        Rectangle {
                                            anchors {
                                                left: parent.left
                                                leftMargin: 35
                                                right: parent.right
                                                rightMargin: 16
                                                bottom: parent.bottom
                                            }
                                            height: 1
                                            color: root.pal.borderSubtle
                                            visible: (typeof bridge !== "undefined") && svcRow.index < bridge.services.length - 1
                                        }
                                    }
                                }
                            }
                        }

                        Item { Layout.preferredHeight: 16 }
                    }
                }

                // TAB 4: SUPPORT
                ScrollView {
                    id: supportScroll
                    anchors.fill: parent
                    clip: true
                    contentWidth: availableWidth
                    visible: root.activeTab === 4
                    opacity: root.activeTab === 4 ? 1.0 : 0.0
                    Behavior on opacity {
                        enabled: !root.reduceMotion
                        NumberAnimation { duration: root.animMs; easing.type: Easing.OutCubic }
                    }

                    ColumnLayout {
                        width: Math.max(260, Math.min(supportScroll.availableWidth - 48, 560))
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Item { Layout.preferredHeight: 10 }

                        SectionHeader { title: qsTr("Documentation & Source") }

                        AboutCard {
                            Layout.fillWidth: true
                            implicitHeight: supCol.implicitHeight

                            ColumnLayout {
                                id: supCol
                                anchors.fill: parent
                                spacing: 0

                                readonly property var supportItems: [
                                    { label: qsTr("System Architecture"), value: "docs/ARCHITECTURE.md", target: "docs/ARCHITECTURE.md" },
                                    { label: qsTr("Component Inventory"), value: "docs/COMPONENTS.md", target: "docs/COMPONENTS.md" },
                                    { label: qsTr("Building & Packaging"), value: "docs/BUILDING.md", target: "docs/BUILDING.md" },
                                    { label: qsTr("Third-Party Licenses"), value: "docs/THIRD_PARTY_LICENSES.md", target: "docs/THIRD_PARTY_LICENSES.md" },
                                    { label: qsTr("Known Issues"), value: "docs/KNOWN_ISSUES.md", target: "docs/KNOWN_ISSUES.md" },
                                    { label: qsTr("Source Repository"), value: "github.com/itzabhishekgour/tinexus-os", target: "https://github.com/itzabhishekgour/tinexus-os" },
                                    { label: qsTr("Project Licenses"), value: qsTr("GPL-2.0-or-later (Core & Apps) • Apache-2.0 (Common & SDK)"), target: "" }
                                ]

                                Repeater {
                                    model: supCol.supportItems

                                    SupportLinkRow {
                                        required property var modelData
                                        required property int index
                                        objectName: "supportLink" + index
                                        label: modelData.label
                                        subtitle: modelData.value
                                        target: modelData.target
                                        showDivider: index < supCol.supportItems.length - 1
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            Layout.topMargin: 8

                            Item { Layout.fillWidth: true }

                            ActionButton {
                                objectName: "supportCopyReportBtn"
                                text: qsTr("Copy Full Report")
                                iconName: "edit-copy-symbolic"
                                onClicked: if (typeof bridge !== "undefined") bridge.copySystemReport()
                            }

                            ActionButton {
                                objectName: "supportSystemMonitorBtn"
                                text: qsTr("System Monitor…")
                                primary: true
                                onClicked: if (typeof bridge !== "undefined") bridge.launchSystemReport()
                            }
                        }

                        Item { Layout.preferredHeight: 16 }
                    }
                }

                // Floating Toast Feedback Pill
                Rectangle {
                    id: toastPill
                    visible: root.toastText.length > 0
                    anchors {
                        horizontalCenter: parent.horizontalCenter
                        bottom: parent.bottom
                        bottomMargin: 16
                    }
                    width: toastLbl.implicitWidth + 28
                    height: 32
                    radius: 16
                    color: root.isDark ? "#2C2B27" : "#FFFFFF"
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Text {
                        id: toastLbl
                        anchors.centerIn: parent
                        text: root.toastText
                        textFormat: Text.PlainText
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.Medium
                    }
                }
                }
            }

            // ── Bottom Footer (factual attribution & non-affiliation) ─────
            Rectangle {
                color: root.isDark ? "#131210" : root.pal.bgSidebar
                Layout.fillWidth: true
                Layout.preferredHeight: 28

                Rectangle {
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                    }
                    height: 1
                    color: root.pal.borderHairline
                }

                Text {
                    anchors.centerIn: parent
                    text: (typeof bridge !== "undefined" && bridge.baseSystem.toLowerCase().indexOf("ubuntu") !== -1)
                          ? qsTr("Tinexus OS (Aura) • Independent project, not affiliated with or endorsed by Canonical Ltd.")
                          : qsTr("Tinexus OS (Aura) • Independent Linux Desktop Platform")
                    textFormat: Text.PlainText
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(10)
                }
            }
        }
    }
}
