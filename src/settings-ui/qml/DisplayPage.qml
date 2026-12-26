// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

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

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 8

        readonly property int comboWidth: Math.max(136, Math.min(228, Math.round(width * 0.40)))

        // ── Compositor-backed 15s Auto-Revert Confirmation Bar ────────────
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
                        text: "Keep these display settings?"
                        color: root.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: "Reverting automatically in " + root.curRevertSeconds + " s"
                        color: root.pal.textSecondary
                        font.pixelSize: 11
                    }
                }

                Button {
                    text: "Revert"
                    onClicked: if (typeof bridge !== "undefined") bridge.revertDisplayChanges()
                }
                Button {
                    text: "Keep Changes"
                    highlighted: true
                    onClicked: if (typeof bridge !== "undefined") bridge.keepDisplayChanges()
                }
            }
        }

        Item { height: 2 }

        // ── Connected Display Selector / Hero Card ───────────────────────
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

                    // Adaptive Monitor Graphic (resizes aspect ratio + badge from live resolution)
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

                    // Title & Live Mode Summary
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 3

                        Text {
                            text: root.curTitle
                            textFormat: Text.PlainText
                            color: root.pal.textPrimary
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: root.curSubtitle
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: 12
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
                                        resolutionText: modelData.resolution
                                        isBuiltIn: modelData.isBuiltIn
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
                                                text: modelData.title
                                                textFormat: Text.PlainText
                                                color: root.pal.textPrimary
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }

                                            Rectangle {
                                                visible: modelData.isPrimary
                                                radius: 4
                                                color: root.acc.primary
                                                implicitWidth: primLbl.implicitWidth + 8
                                                implicitHeight: 15

                                                Text {
                                                    id: primLbl
                                                    anchors.centerIn: parent
                                                    text: "Primary"
                                                    color: root.acc.btn_text
                                                    font.pixelSize: 9
                                                    font.weight: Font.DemiBold
                                                }
                                            }
                                        }

                                        Text {
                                            text: (modelData.enabled !== false)
                                                  ? (modelData.connector + " · " + modelData.resolution + " · " + modelData.refreshRate)
                                                  : (modelData.connector + " · Turned off")
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: 10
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
                                    onClicked: if (typeof bridge !== "undefined") bridge.selectDisplay(index)
                                }
                            }
                        }
                    }

                    // Interactive Drag-to-Arrange Canvas (1 to N displays)
                    MonitorArrangementCanvas {
                        Layout.fillWidth: true
                        height: 162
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
                                  ? "Displays are mirrored (aspect ratio preserved)"
                                  : "Drag displays to match your desk arrangement"
                            color: root.pal.textSecondary
                            font.pixelSize: 11
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Button {
                            text: "Identify"
                            font.pixelSize: 11
                            implicitHeight: 26
                            onClicked: if (typeof bridge !== "undefined") bridge.identifyDisplays()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: root.pal.borderSubtle
                    }

                    // Dynamic Projection / Multiple Displays Mode Switcher (1 to N monitors)
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: {
                                const opts = [
                                    { kind: "proj", mode: 0, label: "Extend", icon: "projection-extend-symbolic" },
                                    { kind: "proj", mode: 1, label: "Mirror", icon: "projection-mirror-symbolic" }
                                ];
                                for (let i = 0; i < root.displayList.length; ++i) {
                                    const d = root.displayList[i];
                                    opts.push({
                                        kind: "only",
                                        idx: i,
                                        label: "Only " + (d.connector || ("Display " + (i + 1))),
                                        icon: d.isBuiltIn ? "video-display-symbolic" : "projection-external-only-symbolic"
                                    });
                                }
                                return opts;
                            }

                            delegate: Rectangle {
                                id: projBtn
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
                                        source: "image://tinexus/" + modelData.icon + "?color=" +
                                                encodeURIComponent(projBtn.active ? root.acc.btn_text : root.pal.textPrimary)
                                        fillMode: Image.PreserveAspectFit
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    Text {
                                        text: modelData.label
                                        color: projBtn.active ? root.acc.btn_text : root.pal.textPrimary
                                        font.pixelSize: 11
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
                                        if (modelData.kind === "proj") {
                                            bridge.setProjectionMode(modelData.mode);
                                        } else {
                                            bridge.setSingleDisplayOnly(modelData.idx);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Section 1: Resolution & Scaling ──────────────────────────────
        Text {
            text: "Resolution & Scaling"
            color: root.pal.textSecondary
            font.pixelSize: 12
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 4
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: resCol.implicitHeight

            ColumnLayout {
                id: resCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Resolution"
                    subtitle: root.displayList.length > 1
                              ? ("Screen size for " + root.curConnector)
                              : "Set screen dimensions"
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
                    title: "Refresh Rate"
                    subtitle: "Higher rates make motion look smoother"
                    showSeparator: true

                    TinexusComboBox {
                        id: refreshBox
                        width: pageColumn.comboWidth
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
                                resolutionBox.currentIndex = bridge.currentResolutionIndex
                                refreshBox.currentIndex = bridge.currentRefreshIndex
                            }
                        })
                    }
                }

                TinexusSettingRow {
                    visible: root.displayList.length > 1
                    title: "Use this display"
                    subtitle: (root.curDisplayEnabled && root.curEnabledCount <= 1)
                              ? "At least one display must stay enabled"
                              : ("Enable or disable " + root.curConnector)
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
                    title: "Primary Display"
                    subtitle: root.curDisplayPrimary
                              ? "Dock and notifications appear on this screen"
                              : "Use this display for dock and notifications"
                    showSeparator: true

                    Button {
                        text: root.curDisplayPrimary ? "Primary" : "Make Primary"
                        enabled: root.curDisplayEnabled && !root.curDisplayPrimary
                        onClicked: if (typeof bridge !== "undefined") bridge.setOutputPrimary(root.activeDisplayIdx)
                    }
                }

                TinexusSettingRow {
                    title: "Display Scaling"
                    subtitle: "Make text and interface elements larger"
                    showSeparator: true

                    TinexusComboBox {
                        width: pageColumn.comboWidth
                        enabled: root.curDisplayEnabled
                        model: ["100% (Native)", "125% (Balanced)", "150% (Sharp)", "200% (HiDPI)"]
                        currentIndex: typeof bridge !== "undefined" ? bridge.displayScaleIndex : 0
                        onActivated: (index) => {
                            if (typeof bridge !== "undefined") bridge.setDisplayScaleIndex(index)
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Orientation"
                    subtitle: "Rotate " + root.curConnector
                    showSeparator: false

                    TinexusComboBox {
                        width: pageColumn.comboWidth
                        enabled: root.curDisplayEnabled
                        model: ["Landscape (0°)", "Portrait (90°)", "Landscape flipped (180°)", "Portrait flipped (270°)"]
                        currentIndex: root.curDisplayTransform
                        onActivated: (index) => {
                            if (typeof bridge !== "undefined") bridge.setOutputTransform(root.activeDisplayIdx, index)
                        }
                    }
                }
            }
        }

        // ── Section 2: Brightness & Color ────────────────────────────────
        Text {
            text: "Brightness & Color"
            color: root.pal.textSecondary
            font.pixelSize: 12
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 4
        }

        TinexusCard {
            id: colorCard
            Layout.fillWidth: true
            implicitHeight: colorCol.implicitHeight

            readonly property int sliderWidth: Math.max(116, Math.min(188, Math.round(pageColumn.width * 0.30)))

            ColumnLayout {
                id: colorCol
                anchors.fill: parent
                spacing: 0

                // Row 1: Screen Brightness (only controllable via backlight on built-in panel)
                Item {
                    Layout.fillWidth: true
                    height: 38
                    opacity: root.curHasBrightness ? 1.0 : 0.55

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: root.curHasBrightness ? "Screen Brightness" : "Screen Brightness (external — use monitor buttons)"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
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
                                width: colorCard.sliderWidth
                                Layout.preferredWidth: colorCard.sliderWidth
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
                                Layout.preferredWidth: 46
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(brightnessSlider._liveValue) + "%"
                                color: root.pal.textSecondary
                                font.pixelSize: 12
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: root.pal.borderSubtle
                    }
                }

                // Row 2: Night Light
                TinexusSettingRow {
                    title: "Night Light"
                    subtitle: root.curNightLight
                              ? ("Warm " + root.curNightTemp + "K tint active to reduce eye strain")
                              : "Shift screen colors warmer at night"
                    showSeparator: true

                    TinexusSwitch {
                        checked: root.curNightLight
                        onToggled: (val) => {
                            if (typeof bridge !== "undefined") bridge.setNightLight(val)
                        }
                    }
                }

                // Row 3: Color Temperature
                Item {
                    Layout.fillWidth: true
                    height: 44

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
                                text: "Color Temperature"
                                color: root.curNightLight ? root.pal.textPrimary : root.pal.textSecondary
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: root.curNightLight
                                      ? "Adjust warmth from amber to daylight"
                                      : "Turn on Night Light to adjust"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            TinexusSlider {
                                id: nightLightTempSlider
                                width: colorCard.sliderWidth
                                Layout.preferredWidth: colorCard.sliderWidth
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

                            Item {
                                Layout.preferredWidth: 15
                                Layout.preferredHeight: 15
                            }

                            Text {
                                Layout.preferredWidth: 46
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(nightLightTempSlider._liveValue) + "K"
                                color: root.curNightLight ? root.pal.textPrimary : root.pal.textSecondary
                                font.pixelSize: 12
                            }
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: root.pal.borderSubtle
                    }
                }

                // Row 4: Variable Refresh Rate (VRR)
                TinexusSettingRow {
                    title: "Variable Refresh Rate (VRR)"
                    subtitle: root.curVrrSupported
                              ? "Sync refresh rate dynamically to reduce tearing"
                              : "Not supported by this display"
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

        Item { height: 10 }
    }
}
