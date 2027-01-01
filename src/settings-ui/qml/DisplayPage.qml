// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "displayPage"

    onVisibleChanged: {
        if (visible && typeof bridge !== "undefined") {
            bridge.refreshDisplayHardware()
        }
    }

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property var displayList: (typeof bridge !== "undefined" && bridge.displays && bridge.displays.length > 0)
                                       ? bridge.displays
                                       : [{
                                             connector: "eDP-1",
                                             title: "Built-in Display",
                                             subtitle: "eDP-1 · 1920 × 1080 · 60 Hz",
                                             resolution: "1920 × 1080",
                                             refreshRate: "60 Hz",
                                             scalePercent: 100,
                                             isBuiltIn: true,
                                             isPrimary: true,
                                             enabled: true,
                                             vrrSupported: false,
                                             vrrEnabled: false
                                         }]
    readonly property int activeDisplayIdx: (typeof bridge !== "undefined") ? bridge.selectedDisplayIndex : 0
    readonly property int curProjectionMode: (typeof bridge !== "undefined") ? bridge.projectionMode : 0
    readonly property bool curDisplayEnabled: (typeof bridge !== "undefined") ? bridge.currentDisplayEnabled : true
    readonly property int curEnabledCount: (typeof bridge !== "undefined") ? bridge.enabledDisplayCount : 1
    readonly property bool curDisplayPrimary: (typeof bridge !== "undefined") ? bridge.currentDisplayPrimary : true
    readonly property int curDisplayTransform: (typeof bridge !== "undefined") ? bridge.currentDisplayTransform : 0
    readonly property bool curHasBrightness: (typeof bridge !== "undefined") ? bridge.currentDisplayHasBrightness : true
    readonly property bool curPendingConfirm: (typeof bridge !== "undefined") ? bridge.pendingDisplayConfirm : false
    readonly property int curRevertSeconds: (typeof bridge !== "undefined") ? bridge.displayRevertSeconds : 0
    readonly property int curBrightness: (typeof bridge !== "undefined") ? bridge.brightness : 45
    readonly property bool curNightLight: (typeof bridge !== "undefined") ? bridge.nightLight : false
    readonly property int curNightTemp: (typeof bridge !== "undefined") ? bridge.nightLightTemp : 4000
    readonly property bool curVrrSupported: (typeof bridge !== "undefined") ? bridge.vrrSupported : false
    readonly property bool curVrrEnabled: (typeof bridge !== "undefined") ? bridge.vrrEnabled : false
    readonly property string curConnector: (typeof bridge !== "undefined" && bridge.displayConnector.length > 0)
                                           ? bridge.displayConnector : "eDP-1"
    readonly property string curTitle: (typeof bridge !== "undefined" && bridge.displayTitle.length > 0)
                                       ? bridge.displayTitle : "Built-in Display"
    readonly property string curSubtitle: (typeof bridge !== "undefined" && bridge.displaySubtitle.length > 0)
                                          ? bridge.displaySubtitle : "eDP-1 · 1920 × 1080 · 60 Hz"
    readonly property string curRefreshText: (typeof bridge !== "undefined" && bridge.displayRefreshRate.length > 0)
                                             ? bridge.displayRefreshRate : "60 Hz"
    readonly property string transformShortLabel: {
        if (curDisplayTransform === 1) return "90°"
        if (curDisplayTransform === 2) return "180°"
        if (curDisplayTransform === 3) return "270°"
        return qsTr("Landscape")
    }

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() { pageStack.popSubPage() }
    function resetSubPage() { pageStack.resetToRoot() }
    function openSubPage(name) {
        if (name === "color") pageStack.pushSubPage(colorSubPage)
        else if (name === "options") pageStack.pushSubPage(optionsSubPage)
    }

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: displayRootPage
    }

    // ── Root Overview Page ─────────────────────────────────────────────────
    Component {
        id: displayRootPage

        ScrollView {
            id: dispRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

            ColumnLayout {
                id: pageColumn
                width: Math.max(300, Math.min(dispRootScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                readonly property int comboWidth: Math.max(136, Math.min(228, Math.round(width * 0.40)))
                readonly property int sliderWidth: Math.max(116, Math.min(188, Math.round(width * 0.30)))

                // Compositor-backed 15s Auto-Revert Confirmation Bar
                Rectangle {
                    visible: root.curPendingConfirm
                    Layout.fillWidth: true
                    implicitHeight: 52
                    radius: 10
                    color: root.isDark ? Qt.rgba(78/255, 136/255, 235/255, 0.18) : Qt.rgba(78/255, 136/255, 235/255, 0.12)
                    border.color: root.acc.primary
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 12
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                text: qsTr("Keep these display settings?")
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: qsTr("Reverting automatically in %1 s").arg(root.curRevertSeconds)
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                            }
                        }

                        TinexusButton {
                            text: qsTr("Revert")
                            onClicked: if (typeof bridge !== "undefined") bridge.revertDisplayChanges()
                        }
                        TinexusButton {
                            text: qsTr("Keep Changes")
                            primary: true
                            onClicked: if (typeof bridge !== "undefined") bridge.keepDisplayChanges()
                        }
                    }
                }

                Item { height: 2 }

                // Connected Display Selector / Hero Card
                Loader {
                    Layout.fillWidth: true
                    sourceComponent: root.displayList.length > 1 ? multiMonitorComp : singleMonitorComp
                }

                Component {
                    id: singleMonitorComp

                    TinexusCard {
                        width: pageColumn.width
                        implicitHeight: 78

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 14

                            MonitorGraphic {
                                Layout.preferredWidth: 96
                                Layout.preferredHeight: 62
                                resolutionText: (typeof bridge !== "undefined" && bridge.displayResolution.length > 0)
                                                ? bridge.displayResolution : "1920 × 1080"
                                isBuiltIn: typeof bridge !== "undefined" ? !bridge.isExternalSelected : true
                                selected: true
                                isDark: root.isDark
                                accentColor: root.acc.primary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 3

                                Text {
                                    text: root.curTitle
                                    textFormat: Text.PlainText
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(15)
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: root.curSubtitle
                                    textFormat: Text.PlainText
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(12)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }
                        }
                    }
                }

                Component {
                    id: multiMonitorComp

                    TinexusCard {
                        width: pageColumn.width
                        implicitHeight: multiRow.implicitHeight + 20

                        ColumnLayout {
                            id: multiRow
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Repeater {
                                    model: root.displayList

                                    delegate: Rectangle {
                                        id: dispTile
                                        required property var modelData
                                        required property int index
                                        readonly property bool selected: index === root.activeDisplayIdx
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 140
                                        height: 74
                                        radius: 8
                                        color: selected
                                               ? root.acc.selected_tint
                                               : (tileArea.containsMouse ? root.pal.hoverFill : root.pal.bgCanvas)
                                        border.color: selected ? root.acc.primary : root.pal.borderHairline
                                        border.width: selected ? 2 : 1

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            spacing: 8

                                            MonitorGraphic {
                                                Layout.preferredWidth: 56
                                                Layout.preferredHeight: 40
                                                compact: true
                                                resolutionText: dispTile.modelData.resolution
                                                isBuiltIn: dispTile.modelData.isBuiltIn
                                                selected: dispTile.selected
                                                isDark: root.isDark
                                                accentColor: root.acc.primary
                                                Layout.alignment: Qt.AlignVCenter
                                            }

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.alignment: Qt.AlignVCenter
                                                spacing: 2

                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 5

                                                    Text {
                                                        text: dispTile.modelData.title
                                                        textFormat: Text.PlainText
                                                        color: root.pal.textPrimary
                                                        font.pixelSize: Theme.sp(13)
                                                        font.weight: Font.DemiBold
                                                        elide: Text.ElideRight
                                                        Layout.fillWidth: true
                                                    }

                                                    Rectangle {
                                                        visible: dispTile.modelData.isPrimary
                                                        radius: 4
                                                        color: root.acc.primary
                                                        implicitWidth: primLbl.implicitWidth + 8
                                                        implicitHeight: 15

                                                        Text {
                                                            id: primLbl
                                                            anchors.centerIn: parent
                                                            text: qsTr("Primary")
                                                            color: root.acc.btn_text
                                                            font.pixelSize: 9
                                                            font.weight: Font.DemiBold
                                                        }
                                                    }
                                                }

                                                Text {
                                                    text: (dispTile.modelData.enabled !== false)
                                                          ? (dispTile.modelData.connector + " · " + dispTile.modelData.resolution + " · " + dispTile.modelData.refreshRate)
                                                          : (dispTile.modelData.connector + " · " + qsTr("Turned off"))
                                                    textFormat: Text.PlainText
                                                    color: root.pal.textSecondary
                                                    font.pixelSize: Theme.sp(10)
                                                    elide: Text.ElideRight
                                                    Layout.fillWidth: true
                                                }
                                            }
                                        }

                                        MouseArea {
                                            id: tileArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: if (typeof bridge !== "undefined") bridge.selectDisplay(dispTile.index)
                                        }
                                    }
                                }
                            }

                            MonitorArrangementCanvas {
                                Layout.fillWidth: true
                                height: 156
                                displays: root.displayList
                                selectedIndex: root.activeDisplayIdx
                                projectionMode: root.curProjectionMode
                                isDark: root.isDark
                                acc: root.acc
                                pal: root.pal
                                onDisplaySelected: (idx) => {
                                    if (typeof bridge !== "undefined") bridge.selectDisplay(idx)
                                }
                                onDisplayMoved: (idx, lx, ly) => {
                                    if (typeof bridge !== "undefined") bridge.setOutputPosition(idx, lx, ly)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Text {
                                    text: root.curProjectionMode === 1
                                          ? qsTr("Displays are mirrored (aspect ratio preserved)")
                                          : qsTr("Drag displays to match your desk arrangement")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }

                                TinexusButton {
                                    text: qsTr("Identify")
                                    onClicked: if (typeof bridge !== "undefined") bridge.identifyDisplays()
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                height: 1
                                color: root.pal.borderSubtle
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 6

                                Repeater {
                                    model: {
                                        const opts = [
                                            { kind: "proj", mode: 0, label: qsTr("Extend"), icon: "projection-extend-symbolic" },
                                            { kind: "proj", mode: 1, label: qsTr("Mirror"), icon: "projection-mirror-symbolic" }
                                        ];
                                        for (let i = 0; i < root.displayList.length; ++i) {
                                            const d = root.displayList[i];
                                            opts.push({
                                                kind: "only",
                                                idx: i,
                                                label: qsTr("Only %1").arg(d.connector || ("Display " + (i + 1))),
                                                icon: d.isBuiltIn ? "video-display-symbolic" : "projection-external-only-symbolic"
                                            });
                                        }
                                        return opts;
                                    }

                                    delegate: Rectangle {
                                        id: projBtn
                                        required property var modelData
                                        readonly property bool active: modelData.kind === "proj"
                                                                       ? (root.curProjectionMode === modelData.mode)
                                                                       : (root.curProjectionMode === 2 && root.displayList[modelData.idx] && root.displayList[modelData.idx].enabled !== false && root.curEnabledCount === 1)
                                        implicitWidth: Math.max(96, projRow.implicitWidth + 18)
                                        height: 30
                                        radius: 7
                                        color: active
                                               ? root.acc.primary
                                               : (projArea.pressed ? root.pal.pressedFill : (projArea.containsMouse ? root.pal.hoverFill : root.pal.bgCanvas))
                                        border.color: active ? root.acc.primary : root.pal.borderHairline
                                        border.width: 1

                                        Behavior on color {
                                            ColorAnimation { duration: 110; easing.type: Easing.OutCubic }
                                        }

                                        RowLayout {
                                            id: projRow
                                            anchors.centerIn: parent
                                            spacing: 5

                                            Image {
                                                width: 14
                                                height: 14
                                                sourceSize: Qt.size(14, 14)
                                                source: "image://tinexus/" + projBtn.modelData.icon + "?color=" +
                                                        encodeURIComponent(projBtn.active ? root.acc.btn_text : root.pal.textPrimary)
                                                fillMode: Image.PreserveAspectFit
                                                Layout.alignment: Qt.AlignVCenter
                                            }

                                            Text {
                                                text: projBtn.modelData.label
                                                color: projBtn.active ? root.acc.btn_text : root.pal.textPrimary
                                                font.pixelSize: Theme.sp(11)
                                                font.weight: projBtn.active ? Font.DemiBold : Font.Medium
                                                Layout.alignment: Qt.AlignVCenter
                                            }
                                        }

                                        MouseArea {
                                            id: projArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (typeof bridge === "undefined") return;
                                                if (projBtn.modelData.kind === "proj") {
                                                    bridge.setProjectionMode(projBtn.modelData.mode);
                                                } else {
                                                    bridge.setSingleDisplayOnly(projBtn.modelData.idx);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Quick Primary Settings Card (most used right on root)
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: quickCol.implicitHeight

                    ColumnLayout {
                        id: quickCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusSettingRow {
                            title: qsTr("Resolution")
                            subtitle: root.displayList.length > 1
                                      ? qsTr("Screen size for %1").arg(root.curConnector)
                                      : qsTr("Set screen dimensions")
                            showSeparator: true

                            TinexusComboBox {
                                id: resolutionBox
                                objectName: "resolutionComboBox"
                                width: pageColumn.comboWidth
                                enabled: root.curDisplayEnabled
                                model: (typeof bridge !== "undefined" && bridge.availableResolutions.length > 0)
                                       ? bridge.availableResolutions
                                       : ["1920 × 1080 (Recommended)"]
                                currentIndex: typeof bridge !== "undefined" ? bridge.currentResolutionIndex : 0
                                onActivated: (index) => {
                                    if (typeof bridge !== "undefined") bridge.setDisplayResolutionIndex(index)
                                }
                            }
                        }

                        TinexusSettingRow {
                            title: qsTr("Display Scaling")
                            subtitle: qsTr("Make text and interface elements larger")
                            showSeparator: true

                            TinexusComboBox {
                                width: pageColumn.comboWidth
                                enabled: root.curDisplayEnabled
                                model: [qsTr("100% (Native)"), qsTr("125% (Balanced)"), qsTr("150% (Sharp)"), qsTr("200% (HiDPI)")]
                                currentIndex: typeof bridge !== "undefined" ? bridge.displayScaleIndex : 0
                                onActivated: (index) => {
                                    if (typeof bridge !== "undefined") bridge.setDisplayScaleIndex(index)
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(44 * Math.max(1.0, Theme.fontScale))
                            opacity: root.curHasBrightness ? 1.0 : 0.55

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                Text {
                                    text: root.curHasBrightness
                                          ? qsTr("Screen Brightness")
                                          : qsTr("Screen Brightness (external)")
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(13)
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 110
                                }

                                RowLayout {
                                    spacing: 8
                                    Layout.alignment: Qt.AlignVCenter

                                    Image {
                                        width: 13
                                        height: 13
                                        sourceSize: Qt.size(13, 13)
                                        source: "image://tinexus/display-brightness-low-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                        fillMode: Image.PreserveAspectFit
                                        opacity: 0.78
                                    }

                                    TinexusSlider {
                                        id: brightnessSlider
                                        width: pageColumn.sliderWidth
                                        Layout.preferredWidth: pageColumn.sliderWidth
                                        from: 10
                                        to: 100
                                        enabled: root.curHasBrightness
                                        value: root.curBrightness
                                        onMoved: (val) => {
                                            if (typeof bridge !== "undefined") bridge.setBrightness(Math.round(val))
                                        }
                                    }

                                    Image {
                                        width: 15
                                        height: 15
                                        sourceSize: Qt.size(15, 15)
                                        source: "image://tinexus/display-brightness-high-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                        fillMode: Image.PreserveAspectFit
                                        opacity: 0.88
                                    }

                                    Text {
                                        Layout.preferredWidth: 44
                                        horizontalAlignment: Text.AlignRight
                                        text: Math.round(brightnessSlider._liveValue) + "%"
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                    }
                                }
                            }
                        }

                        Connections {
                            target: typeof bridge !== "undefined" ? bridge : null
                            function onDisplayHardwareChanged() {
                                Qt.callLater(function() {
                                    if (typeof bridge !== "undefined") {
                                        resolutionBox.currentIndex = bridge.currentResolutionIndex
                                    }
                                })
                            }
                        }
                    }
                }

                // Clean Drill-Down Options
                Text {
                    text: qsTr("More Display Settings")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: moreCol.implicitHeight

                    ColumnLayout {
                        id: moreCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("Night Light & Color")
                            subtitle: qsTr("Warmer screen tint to reduce eye strain")
                            iconName: "weather-clear-night-symbolic"
                            iconColor: "#F2994A"
                            valueText: root.curNightLight ? qsTr("%1K").arg(root.curNightTemp) : qsTr("Off")
                            isFirst: true
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(colorSubPage)
                        }

                        TinexusNavRow {
                            title: qsTr("Advanced Display Options")
                            subtitle: qsTr("Refresh rate, orientation, primary, and VRR")
                            iconName: "video-display-symbolic"
                            iconColor: root.acc.primary
                            valueText: root.curRefreshText + " · " + root.transformShortLabel
                            isLast: true
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(optionsSubPage)
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 1: Night Light & Color ─────────────────────────────────────
    Component {
        id: colorSubPage

        ScrollView {
            id: colorScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Night Light & Color")

            ColumnLayout {
                id: colorPageCol
                width: Math.max(300, Math.min(colorScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                readonly property int sliderWidth: Math.max(116, Math.min(188, Math.round(width * 0.30)))

                Item { height: 2 }

                Text {
                    text: qsTr("Color Temperature")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: colorSubCol.implicitHeight

                    ColumnLayout {
                        id: colorSubCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusSettingRow {
                            title: qsTr("Night Light")
                            subtitle: root.curNightLight
                                      ? qsTr("Warm %1K tint active to reduce eye strain").arg(root.curNightTemp)
                                      : qsTr("Shift screen colors warmer at night")
                            showSeparator: true

                            TinexusSwitch {
                                checked: root.curNightLight
                                onToggled: (val) => {
                                    if (typeof bridge !== "undefined") bridge.setNightLight(val)
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(52 * Math.max(1.0, Theme.fontScale))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 120
                                    spacing: 2

                                    Text {
                                        text: qsTr("Color Temperature")
                                        color: root.curNightLight ? root.pal.textPrimary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: root.curNightLight
                                              ? qsTr("Adjust warmth from amber to daylight")
                                              : qsTr("Turn on Night Light to adjust")
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }

                                RowLayout {
                                    spacing: 8
                                    Layout.alignment: Qt.AlignVCenter

                                    TinexusSlider {
                                        id: nightLightTempSlider
                                        width: colorPageCol.sliderWidth
                                        Layout.preferredWidth: colorPageCol.sliderWidth
                                        from: 2700
                                        to: 6500
                                        stepSize: 100
                                        gradientTrack: true
                                        gradientStart: "#F2BC79"
                                        gradientEnd: "#DCE8F9"
                                        showThumbWhenDisabled: false
                                        enabled: root.curNightLight
                                        value: root.curNightTemp
                                        onPressedChanged: {
                                            if (typeof bridge !== "undefined") bridge.setNightLightDragging(pressed)
                                        }
                                        onMoved: (val) => {
                                            if (typeof bridge !== "undefined") bridge.previewNightLightTemp(Math.round(val))
                                        }
                                        onReleased: (val) => {
                                            if (typeof bridge !== "undefined") bridge.setNightLightTemp(Math.round(val))
                                        }
                                    }

                                    Text {
                                        Layout.preferredWidth: 48
                                        horizontalAlignment: Text.AlignRight
                                        text: Math.round(nightLightTempSlider._liveValue) + "K"
                                        color: root.curNightLight ? root.pal.textPrimary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                    }
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 2: Advanced Display Options ────────────────────────────────
    Component {
        id: optionsSubPage

        ScrollView {
            id: optScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Advanced Display Options")

            ColumnLayout {
                id: optPageCol
                width: Math.max(300, Math.min(optScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                readonly property int comboWidth: Math.max(136, Math.min(228, Math.round(width * 0.40)))

                Item { height: 2 }

                Text {
                    text: root.displayList.length > 1
                          ? qsTr("Options for %1").arg(root.curConnector)
                          : qsTr("Display Options")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: optCol.implicitHeight

                    ColumnLayout {
                        id: optCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusSettingRow {
                            title: qsTr("Refresh Rate")
                            subtitle: qsTr("Higher rates make motion look smoother")
                            showSeparator: true

                            TinexusComboBox {
                                id: refreshBox
                                width: optPageCol.comboWidth
                                enabled: root.curDisplayEnabled
                                model: (typeof bridge !== "undefined" && bridge.availableRefreshRates.length > 0)
                                       ? bridge.availableRefreshRates
                                       : ["60 Hz"]
                                currentIndex: typeof bridge !== "undefined" ? bridge.currentRefreshIndex : 0
                                onActivated: (index) => {
                                    if (typeof bridge !== "undefined") bridge.setDisplayRefreshIndex(index)
                                }
                            }
                        }

                        Connections {
                            target: typeof bridge !== "undefined" ? bridge : null
                            function onDisplayHardwareChanged() {
                                Qt.callLater(function() {
                                    if (typeof bridge !== "undefined") {
                                        refreshBox.currentIndex = bridge.currentRefreshIndex
                                    }
                                })
                            }
                        }

                        TinexusSettingRow {
                            visible: root.displayList.length > 1
                            title: qsTr("Use this display")
                            subtitle: (root.curDisplayEnabled && root.curEnabledCount <= 1)
                                      ? qsTr("At least one display must stay enabled")
                                      : qsTr("Enable or disable %1").arg(root.curConnector)
                            showSeparator: true

                            TinexusSwitch {
                                checked: root.curDisplayEnabled
                                enabled: !root.curDisplayEnabled || root.curEnabledCount > 1
                                onToggled: (val) => {
                                    if (typeof bridge !== "undefined") bridge.setOutputEnabled(root.activeDisplayIdx, val)
                                }
                            }
                        }

                        TinexusSettingRow {
                            visible: root.displayList.length > 1
                            title: qsTr("Primary Display")
                            subtitle: root.curDisplayPrimary
                                      ? qsTr("Dock and notifications appear on this screen")
                                      : qsTr("Use this display for dock and notifications")
                            showSeparator: true

                            TinexusButton {
                                text: root.curDisplayPrimary ? qsTr("Primary") : qsTr("Make Primary")
                                enabled: root.curDisplayEnabled && !root.curDisplayPrimary
                                onClicked: if (typeof bridge !== "undefined") bridge.setOutputPrimary(root.activeDisplayIdx)
                            }
                        }

                        TinexusSettingRow {
                            title: qsTr("Orientation")
                            subtitle: qsTr("Rotate %1").arg(root.curConnector)
                            showSeparator: true

                            TinexusComboBox {
                                width: optPageCol.comboWidth
                                enabled: root.curDisplayEnabled
                                model: [qsTr("Landscape (0°)"), qsTr("Portrait (90°)"), qsTr("Landscape flipped (180°)"), qsTr("Portrait flipped (270°)")]
                                currentIndex: root.curDisplayTransform
                                onActivated: (index) => {
                                    if (typeof bridge !== "undefined") bridge.setOutputTransform(root.activeDisplayIdx, index)
                                }
                            }
                        }

                        TinexusSettingRow {
                            title: qsTr("Variable Refresh Rate (VRR)")
                            subtitle: root.curVrrSupported
                                      ? qsTr("Sync refresh rate dynamically to reduce tearing")
                                      : qsTr("Not supported by this display")
                            showSeparator: false

                            TinexusSwitch {
                                checked: root.curVrrEnabled
                                enabled: root.curVrrSupported
                                onToggled: (val) => {
                                    if (typeof bridge !== "undefined") bridge.setVrrEnabled(val)
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }
}
