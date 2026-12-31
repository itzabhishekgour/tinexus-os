// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "appearancePage"

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property string curTheme: (typeof bridge !== "undefined" && bridge.themeMode.length > 0) ? bridge.themeMode : "Dark"
    readonly property int curAccentIdx: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
    readonly property int curFontIdx: (typeof bridge !== "undefined") ? bridge.fontSizeIndex : 1
    readonly property int curWallIdx: (typeof bridge !== "undefined") ? bridge.wallpaperIndex : 0
    readonly property var activeWallEntry: (typeof bridge !== "undefined" && bridge.wallpapers && root.curWallIdx >= 0 && root.curWallIdx < bridge.wallpapers.length)
                                           ? bridge.wallpapers[root.curWallIdx] : null

    function fileUrlFromPath(p) {
        if (!p || String(p).length === 0) return ""
        const s = String(p)
        if (s.indexOf("file://") === 0) return s
        return "file://" + s.split("/").map(encodeURIComponent).join("/")
    }

    readonly property string activeLightWall: (activeWallEntry && (activeWallEntry.lightPath || activeWallEntry.path))
                                              ? fileUrlFromPath(activeWallEntry.lightPath || activeWallEntry.path) : ""
    readonly property string activeDarkWall: (activeWallEntry && (activeWallEntry.darkPath || activeWallEntry.path))
                                             ? fileUrlFromPath(activeWallEntry.darkPath || activeWallEntry.path) : ""
    readonly property color lightAccentPrimary: Theme.accent(false, root.curAccentIdx).primary
    readonly property color darkAccentPrimary: Theme.accent(true, root.curAccentIdx).primary

    readonly property string accentLabel: (Theme.swatches && root.curAccentIdx >= 0 && root.curAccentIdx < Theme.swatches.length)
                                          ? Theme.swatches[root.curAccentIdx].name : "Accent"
    readonly property string fontLabel: {
        if (root.curFontIdx === 0) return qsTr("Small")
        if (root.curFontIdx === 2) return qsTr("Large")
        if (root.curFontIdx === 3) return qsTr("Larger")
        return qsTr("Default")
    }
    readonly property string wallLabel: (activeWallEntry && activeWallEntry.name) ? String(activeWallEntry.name) : qsTr("Default")
    readonly property string switcherLabel: (typeof bridge !== "undefined" && bridge.alttabStyle === "stage")
                                            ? qsTr("Jelly stage") : qsTr("Live grid")

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() { pageStack.popSubPage() }
    function resetSubPage() { pageStack.resetToRoot() }
    function openSubPage(name) {
        if (name === "accent") pageStack.pushSubPage(accentSubPage)
        else if (name === "wallpaper") pageStack.pushSubPage(wallpaperSubPage)
        else if (name === "switcher") pageStack.pushSubPage(switcherSubPage)
    }

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: appearanceRootPage
    }

    // ── Root Overview Page ─────────────────────────────────────────────────
    Component {
        id: appearanceRootPage

        ScrollView {
            id: appRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

            ColumnLayout {
                width: Math.max(300, Math.min(appRootScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                Text {
                    text: qsTr("Theme")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: themeCol.implicitHeight + 24

                    ColumnLayout {
                        id: themeCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Repeater {
                                model: [
                                    { mode: "Light", label: qsTr("Light") },
                                    { mode: "Dark",  label: qsTr("Dark")  },
                                    { mode: "Auto",  label: qsTr("Auto")  }
                                ]

                                delegate: Item {
                                    id: modeOpt
                                    required property var modelData
                                    readonly property bool selected: root.curTheme.toLowerCase() === modelData.mode.toLowerCase()
                                    Layout.fillWidth: true
                                    implicitHeight: modeCol.implicitHeight
                                    height: implicitHeight

                                    ColumnLayout {
                                        id: modeCol
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        spacing: 6

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 76
                                            radius: 9
                                            color: modeOpt.modelData.mode === "Dark" ? "#101622" : "#C5DDF4"
                                            border.color: modeOpt.selected ? root.acc.primary : root.pal.borderHairline
                                            border.width: modeOpt.selected ? 2 : 1
                                            clip: true

                                            Rectangle {
                                                anchors.fill: parent
                                                anchors.margins: modeOpt.selected ? 2 : 1
                                                radius: 7
                                                clip: true

                                                gradient: Gradient {
                                                    GradientStop {
                                                        position: 0.0
                                                        color: modeOpt.modelData.mode === "Dark" ? "#1D2C44" : "#9EC5EB"
                                                    }
                                                    GradientStop {
                                                        position: 1.0
                                                        color: modeOpt.modelData.mode === "Dark" ? "#0F1520" : "#EAE2D3"
                                                    }
                                                }

                                                Image {
                                                    anchors.fill: parent
                                                    visible: source.toString().length > 0 && status !== Image.Error
                                                    source: modeOpt.modelData.mode === "Dark" ? root.activeDarkWall : root.activeLightWall
                                                    sourceSize.width: 240
                                                    sourceSize.height: 140
                                                    fillMode: Image.PreserveAspectCrop
                                                    asynchronous: true
                                                    cache: false
                                                }

                                                Rectangle {
                                                    visible: modeOpt.modelData.mode !== "Dark"
                                                    x: 12
                                                    y: 12
                                                    width: parent.width - 24
                                                    height: parent.height - 20
                                                    radius: 5
                                                    color: "#FFFFFF"
                                                    border.color: "#D3D0C7"
                                                    border.width: 1

                                                    Rectangle {
                                                        x: 1; y: 1
                                                        width: Math.max(22, Math.round(parent.width * 0.28))
                                                        height: parent.height - 2
                                                        radius: 4
                                                        color: "#EAE8E2"
                                                    }

                                                    Rectangle {
                                                        x: Math.max(26, Math.round(parent.width * 0.34))
                                                        y: 8
                                                        width: Math.min(28, Math.round(parent.width * 0.25))
                                                        height: 6
                                                        radius: 3
                                                        color: root.lightAccentPrimary
                                                    }
                                                }

                                                Canvas {
                                                    visible: modeOpt.modelData.mode === "Auto"
                                                    anchors.fill: parent
                                                    readonly property string darkWallUrl: modeOpt.modelData.mode === "Auto" ? root.activeDarkWall : ""
                                                    readonly property color accentCol: root.darkAccentPrimary

                                                    function reloadDark() {
                                                        if (visible && darkWallUrl.length > 0) loadImage(darkWallUrl)
                                                    }

                                                    Component.onCompleted: reloadDark()
                                                    onVisibleChanged: if (visible) { reloadDark(); requestPaint() }
                                                    onDarkWallUrlChanged: {
                                                        if (!visible) return
                                                        reloadDark()
                                                        requestPaint()
                                                    }
                                                    onAccentColChanged: if (visible) requestPaint()
                                                    onImageLoaded: if (visible) requestPaint()
                                                    onWidthChanged: if (visible) requestPaint()
                                                    onHeightChanged: if (visible) requestPaint()

                                                    onPaint: {
                                                        var ctx = getContext("2d")
                                                        ctx.clearRect(0, 0, width, height)
                                                        ctx.save()
                                                        ctx.beginPath()
                                                        ctx.moveTo(width * 0.62, 0)
                                                        ctx.lineTo(width, 0)
                                                        ctx.lineTo(width, height)
                                                        ctx.lineTo(width * 0.38, height)
                                                        ctx.closePath()
                                                        ctx.clip()

                                                        if (darkWallUrl.length > 0 && isImageLoaded(darkWallUrl)) {
                                                            ctx.drawImage(darkWallUrl, 0, 0, width, height)
                                                        } else {
                                                            var dg = ctx.createLinearGradient(0, 0, 0, height)
                                                            dg.addColorStop(0.0, "#1D2C44")
                                                            dg.addColorStop(1.0, "#0F1520")
                                                            ctx.fillStyle = dg
                                                            ctx.fillRect(0, 0, width, height)
                                                        }

                                                        ctx.fillStyle = "#242320"
                                                        ctx.strokeStyle = "#3E3B36"
                                                        ctx.lineWidth = 1
                                                        ctx.beginPath()
                                                        ctx.roundedRect(12, 12, width - 24, height - 20, 5, 5)
                                                        ctx.fill()
                                                        ctx.stroke()

                                                        ctx.fillStyle = accentCol.toString()
                                                        ctx.beginPath()
                                                        ctx.roundedRect(width * 0.64, 20, 16, 6, 3, 3)
                                                        ctx.fill()
                                                        ctx.restore()

                                                        ctx.beginPath()
                                                        ctx.moveTo(width * 0.62, 0)
                                                        ctx.lineTo(width * 0.38, height)
                                                        ctx.strokeStyle = "rgba(255,255,255,0.65)"
                                                        ctx.lineWidth = 1.2
                                                        ctx.stroke()
                                                    }
                                                }

                                                Rectangle {
                                                    visible: modeOpt.modelData.mode === "Dark"
                                                    x: 12
                                                    y: 12
                                                    width: parent.width - 24
                                                    height: parent.height - 20
                                                    radius: 5
                                                    color: "#242320"
                                                    border.color: "#44413B"
                                                    border.width: 1

                                                    Rectangle {
                                                        x: 1; y: 1
                                                        width: Math.max(22, Math.round(parent.width * 0.28))
                                                        height: parent.height - 2
                                                        radius: 4
                                                        color: "#151412"
                                                    }

                                                    Rectangle {
                                                        x: Math.max(26, Math.round(parent.width * 0.34))
                                                        y: 8
                                                        width: Math.min(28, Math.round(parent.width * 0.25))
                                                        height: 6
                                                        radius: 3
                                                        color: root.darkAccentPrimary
                                                    }
                                                }

                                                Rectangle {
                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    anchors.bottom: parent.bottom
                                                    anchors.bottomMargin: 4
                                                    width: Math.min(54, Math.round(parent.width * 0.44))
                                                    height: 6
                                                    radius: 3
                                                    color: modeOpt.modelData.mode === "Dark"
                                                           ? Qt.rgba(0.15, 0.14, 0.13, 0.85)
                                                           : Qt.rgba(1, 1, 1, 0.78)
                                                    border.color: modeOpt.modelData.mode === "Dark"
                                                                  ? Qt.rgba(1, 1, 1, 0.18)
                                                                  : Qt.rgba(0, 0, 0, 0.12)
                                                    border.width: 1
                                                }

                                                Rectangle {
                                                    anchors.fill: parent
                                                    color: modeArea.containsMouse && !modeOpt.selected
                                                           ? Qt.rgba(1, 1, 1, 0.08)
                                                           : "transparent"
                                                }
                                            }

                                            MouseArea {
                                                id: modeArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: if (typeof bridge !== "undefined") bridge.setThemeMode(modeOpt.modelData.mode)
                                            }
                                        }

                                        Text {
                                            Layout.alignment: Qt.AlignHCenter
                                            text: modeOpt.modelData.label
                                            color: modeOpt.selected ? root.acc.primary : root.pal.textPrimary
                                            font.pixelSize: Theme.sp(12)
                                            font.weight: modeOpt.selected ? Font.DemiBold : Font.Normal
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Clean Drill-Down Rows
                Text {
                    text: qsTr("Customize")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: navCol.implicitHeight

                    ColumnLayout {
                        id: navCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("Accent & Text Size")
                            subtitle: qsTr("Highlight color and interface text scale")
                            iconName: "preferences-desktop-color-symbolic"
                            iconColor: root.acc.primary
                            showValueDot: true
                            valueDotColor: root.acc.primary
                            valueText: qsTr("%1 · %2").arg(root.accentLabel).arg(root.fontLabel)
                            isFirst: true
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(accentSubPage)
                        }

                        TinexusNavRow {
                            title: qsTr("Wallpaper")
                            subtitle: qsTr("Desktop background and display fit mode")
                            iconName: "preferences-desktop-wallpaper-symbolic"
                            iconColor: "#AF52DE"
                            valueText: root.wallLabel
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(wallpaperSubPage)

                            Rectangle {
                                width: 34
                                height: 22
                                radius: 5
                                color: root.pal.bgSidebar
                                border.color: root.pal.borderHairline
                                border.width: 1
                                clip: true

                                Image {
                                    anchors.fill: parent
                                    source: root.isDark ? root.activeDarkWall : root.activeLightWall
                                    sourceSize.width: 68
                                    sourceSize.height: 44
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: false
                                }
                            }
                        }

                        TinexusNavRow {
                            title: qsTr("Window Switcher")
                            subtitle: qsTr("Choose how Alt+Tab displays open windows")
                            iconName: "preferences-system-windows-symbolic"
                            iconColor: "#38BDF8"
                            valueText: root.switcherLabel
                            isLast: true
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(switcherSubPage)
                        }
                    }
                }

                // Motion Accessibility (instant inline toggle)
                Text {
                    text: qsTr("Motion")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: motionCol.implicitHeight

                    ColumnLayout {
                        id: motionCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusSettingRow {
                            title: qsTr("Reduce Motion")
                            subtitle: qsTr("Use short fades instead of window and UI animations")
                            showSeparator: false

                            TinexusSwitch {
                                id: reduceMotionSwitch
                                checked: (typeof bridge !== "undefined" && bridge) ? bridge.reducedMotion : false
                                onToggled: (next) => { if (typeof bridge !== "undefined" && bridge) bridge.setReducedMotion(next) }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 1: Accent & Text Size ──────────────────────────────────────
    Component {
        id: accentSubPage

        ScrollView {
            id: accentScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Accent & Text Size")

            ColumnLayout {
                id: accentPageCol
                width: Math.max(300, Math.min(accentScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                Text {
                    text: qsTr("Accent Color")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: swatchRowWrap.implicitHeight + 28

                    RowLayout {
                        id: swatchRowWrap
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 18
                        anchors.topMargin: 14
                        anchors.bottomMargin: 14
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 110
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 2

                            Text {
                                text: qsTr("System Accent")
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                            }

                            Text {
                                text: qsTr("Highlight color for buttons and selections")
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Row {
                            spacing: Math.max(8, Math.min(14, Math.round((accentPageCol.width - 300) * 0.05)))
                            Layout.alignment: Qt.AlignVCenter

                            Repeater {
                                model: Theme.swatches

                                delegate: Column {
                                    required property var modelData
                                    required property int index
                                    spacing: 4
                                    readonly property var sw: root.isDark ? modelData.dark : modelData.light
                                    readonly property bool isSelected: root.curAccentIdx === index

                                    Rectangle {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: 26
                                        height: 26
                                        radius: 13
                                        color: sw.primary
                                        border.color: isSelected ? root.pal.textPrimary : root.pal.borderHairline
                                        border.width: isSelected ? 2 : 1

                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: sw.btn_text
                                            visible: isSelected
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: if (typeof bridge !== "undefined") bridge.setAccentIndex(index)
                                        }
                                    }

                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.name
                                        color: isSelected ? root.pal.textPrimary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(10)
                                        font.weight: isSelected ? Font.DemiBold : Font.Normal
                                    }
                                }
                            }
                        }
                    }
                }

                Text {
                    text: qsTr("Text Size")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: fontCol.implicitHeight

                    ColumnLayout {
                        id: fontCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusSettingRow {
                            title: qsTr("Interface Text Scale")
                            subtitle: {
                                if (root.curFontIdx === 0) return qsTr("Compact reading size (90%)")
                                if (root.curFontIdx === 2) return qsTr("Easier reading size (112%)")
                                if (root.curFontIdx === 3) return qsTr("Maximum reading size (125%)")
                                return qsTr("Standard reading size (100%)")
                            }
                            showSeparator: false

                            Row {
                                spacing: 4

                                Repeater {
                                    model: [
                                        { idx: 0, label: qsTr("Small")   },
                                        { idx: 1, label: qsTr("Default") },
                                        { idx: 2, label: qsTr("Large")   },
                                        { idx: 3, label: qsTr("Larger")  }
                                    ]

                                    delegate: Rectangle {
                                        id: fontPill
                                        required property var modelData
                                        readonly property bool active: root.curFontIdx === modelData.idx
                                        width: Math.max(46, fontLbl.implicitWidth + 12)
                                        height: 28
                                        radius: 6
                                        color: active
                                               ? root.acc.primary
                                               : (fontArea.pressed ? root.pal.pressedFill : (fontArea.containsMouse ? root.pal.hoverFill : root.pal.inputBg))
                                        border.color: active ? root.acc.primary : root.pal.borderHairline
                                        border.width: 1

                                        Text {
                                            id: fontLbl
                                            anchors.centerIn: parent
                                            text: fontPill.modelData.label
                                            color: fontPill.active ? root.acc.btn_text : root.pal.textPrimary
                                            font.pixelSize: Theme.sp(11)
                                            font.weight: fontPill.active ? Font.DemiBold : Font.Medium
                                        }

                                        MouseArea {
                                            id: fontArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: if (typeof bridge !== "undefined") bridge.setFontSizeIndex(fontPill.modelData.idx)
                                        }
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

    // ── Subpage 2: Wallpaper ───────────────────────────────────────────────
    Component {
        id: wallpaperSubPage

        ScrollView {
            id: wallScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Wallpaper")

            ColumnLayout {
                id: wallPageCol
                width: Math.max(300, Math.min(wallScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.rightMargin: 2

                    Text {
                        text: qsTr("Desktop Background")
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                    }

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        text: qsTr("Choose Image...")
                        onClicked: if (typeof bridge !== "undefined") bridge.pickWallpaperFile()
                    }
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: wallCol.implicitHeight + 24

                    ColumnLayout {
                        id: wallCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12

                        GridLayout {
                            Layout.fillWidth: true
                            columns: wallPageCol.width < 490 ? 2 : (wallPageCol.width < 590 ? 3 : 4)
                            columnSpacing: 10
                            rowSpacing: 10

                            Repeater {
                                model: (typeof bridge !== "undefined") ? bridge.wallpapers : []

                                delegate: Rectangle {
                                    id: wallpaperTile
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 86
                                    radius: 8
                                    readonly property bool isSelected: root.curWallIdx === index
                                    readonly property bool isDynPair: modelData.isDynamic === true && modelData.lightPath && modelData.darkPath
                                    border.color: isSelected ? root.acc.primary : root.pal.borderHairline
                                    border.width: isSelected ? 2 : 1
                                    color: modelData.previewColor || root.pal.bgSidebar
                                    clip: true

                                    Image {
                                        id: tileThumbImg
                                        anchors.fill: parent
                                        source: wallpaperTile.isDynPair
                                            ? root.fileUrlFromPath(wallpaperTile.modelData.darkPath)
                                            : (wallpaperTile.modelData.path ? root.fileUrlFromPath(wallpaperTile.modelData.path) : "")
                                        sourceSize.width: 320
                                        sourceSize.height: 180
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        cache: false
                                        visible: status !== Image.Error
                                    }

                                    readonly property bool tileReady: tileThumbImg.status === Image.Ready &&
                                                                    (!wallpaperTile.isDynPair || !splitCanvas.lightBroken)
                                    readonly property bool tileBroken: tileThumbImg.status === Image.Error ||
                                                                     (wallpaperTile.isDynPair && splitCanvas.lightBroken)

                                    Rectangle {
                                        anchors.fill: parent
                                        visible: wallpaperTile.tileBroken
                                        color: root.isDark ? "#2A1B1E" : "#FBEAEA"

                                        Column {
                                            anchors.centerIn: parent
                                            anchors.verticalCenterOffset: -6
                                            spacing: 2

                                            Text {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                text: "!"
                                                color: root.pal.error
                                                font.pixelSize: Theme.sp(18)
                                                font.weight: Font.Bold
                                            }
                                            Text {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                text: qsTr("Broken image")
                                                color: root.pal.error
                                                font.pixelSize: Theme.sp(10)
                                                font.weight: Font.Medium
                                            }
                                        }
                                    }

                                    Canvas {
                                        id: splitCanvas
                                        anchors.fill: parent
                                        visible: wallpaperTile.isDynPair && !lightBroken
                                        readonly property string lightUrl: wallpaperTile.isDynPair ? root.fileUrlFromPath(wallpaperTile.modelData.lightPath) : ""
                                        property bool lightBroken: false

                                        function reloadLight() {
                                            lightBroken = false
                                            if (lightUrl.length > 0) loadImage(lightUrl)
                                        }

                                        Component.onCompleted: reloadLight()
                                        onLightUrlChanged: reloadLight()
                                        onImageLoaded: {
                                            if (lightUrl.length > 0 && !isImageLoaded(lightUrl)) {
                                                lightBroken = true
                                            } else {
                                                lightBroken = false
                                                requestPaint()
                                            }
                                        }
                                        onWidthChanged: if (width > 0) requestPaint()
                                        onHeightChanged: if (height > 0) requestPaint()

                                        onPaint: {
                                            var ctx = getContext("2d")
                                            ctx.clearRect(0, 0, width, height)
                                            if (lightUrl.length === 0 || !isImageLoaded(lightUrl)) return
                                            var w = width
                                            var h = height
                                            var topCut = w * 0.60
                                            var botCut = w * 0.40

                                            ctx.save()
                                            ctx.beginPath()
                                            ctx.moveTo(0, 0)
                                            ctx.lineTo(topCut, 0)
                                            ctx.lineTo(botCut, h)
                                            ctx.lineTo(0, h)
                                            ctx.closePath()
                                            ctx.clip()
                                            ctx.drawImage(lightUrl, 0, 0, w, h)
                                            ctx.restore()

                                            ctx.save()
                                            ctx.beginPath()
                                            ctx.moveTo(topCut, 0)
                                            ctx.lineTo(botCut, h)
                                            ctx.strokeStyle = "rgba(255, 255, 255, 0.55)"
                                            ctx.lineWidth = 1.5
                                            ctx.stroke()
                                            ctx.restore()
                                        }
                                    }

                                    Rectangle {
                                        visible: wallpaperTile.isDynPair
                                        anchors.top: parent.top
                                        anchors.left: parent.left
                                        anchors.margins: 5
                                        height: 16
                                        width: dynBadgeTxt.implicitWidth + 10
                                        radius: 8
                                        color: Qt.rgba(0, 0, 0, 0.58)
                                        border.color: Qt.rgba(1, 1, 1, 0.22)
                                        border.width: 1

                                        Text {
                                            id: dynBadgeTxt
                                            anchors.centerIn: parent
                                            text: qsTr("Dynamic")
                                            color: "#ffffff"
                                            font.pixelSize: 9
                                            font.weight: Font.DemiBold
                                        }
                                    }

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: 24
                                        gradient: Gradient {
                                            GradientStop { position: 0.0; color: "transparent" }
                                            GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.78) }
                                        }
                                    }

                                    Text {
                                        anchors.bottom: parent.bottom
                                        anchors.bottomMargin: 4
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: wallpaperTile.modelData.name
                                        textFormat: Text.PlainText
                                        color: "#ffffff"
                                        font.pixelSize: Theme.sp(11)
                                        font.weight: wallpaperTile.isSelected ? Font.Bold : Font.Medium
                                        elide: Text.ElideRight
                                        width: parent.width - 8
                                        horizontalAlignment: Text.AlignHCenter
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: wallpaperTile.tileReady ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            if (wallpaperTile.tileReady && typeof bridge !== "undefined") {
                                                bridge.setSelectedWallpaperIndex(wallpaperTile.index)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: root.pal.borderSubtle
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Text {
                                    text: qsTr("Display Mode")
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(12)
                                    font.weight: Font.Medium
                                }
                                Text {
                                    text: qsTr("How the wallpaper scales to fit the screen")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(10)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Row {
                                id: fitModeRow
                                spacing: 4
                                readonly property string curMode: (typeof bridge !== "undefined" && bridge.wallpaperMode) ? bridge.wallpaperMode : "fill"

                                Repeater {
                                    model: [
                                        { id: "fill",    label: qsTr("Fill")    },
                                        { id: "fit",     label: qsTr("Fit")     },
                                        { id: "center",  label: qsTr("Center")  },
                                        { id: "tile",    label: qsTr("Tile")    },
                                        { id: "stretch", label: qsTr("Stretch") }
                                    ]

                                    delegate: Rectangle {
                                        id: fitPill
                                        required property var modelData
                                        readonly property bool active: fitModeRow.curMode === modelData.id
                                        width: Math.max(44, fitLbl.implicitWidth + 14)
                                        height: 26
                                        radius: 6
                                        color: active
                                               ? root.acc.primary
                                               : (fitArea.pressed ? root.pal.pressedFill : (fitArea.containsMouse ? root.pal.hoverFill : root.pal.inputBg))
                                        border.color: active ? root.acc.primary : root.pal.borderHairline
                                        border.width: 1

                                        Text {
                                            id: fitLbl
                                            anchors.centerIn: parent
                                            text: fitPill.modelData.label
                                            color: fitPill.active ? root.acc.btn_text : root.pal.textPrimary
                                            font.pixelSize: Theme.sp(11)
                                            font.weight: fitPill.active ? Font.DemiBold : Font.Medium
                                        }

                                        MouseArea {
                                            id: fitArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: if (typeof bridge !== "undefined") bridge.setWallpaperMode(fitPill.modelData.id)
                                        }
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

    // ── Subpage 3: Window Switcher ─────────────────────────────────────────
    Component {
        id: switcherSubPage

        ScrollView {
            id: switcherScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Window Switcher")

            ColumnLayout {
                width: Math.max(300, Math.min(switcherScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                Text {
                    text: qsTr("Alt+Tab Style")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: switcherCol.implicitHeight + 24

                    ColumnLayout {
                        id: switcherCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12

                        Text {
                            text: qsTr("Choose how Alt+Tab displays open windows. Changes apply immediately without restarting.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(12)
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Repeater {
                                model: [
                                    { style: "grid",  label: qsTr("Live grid"),   hint: qsTr("Balanced grid of live previews") },
                                    { style: "stage", label: qsTr("Jelly stage"), hint: qsTr("Centered focus stage & icon strip") }
                                ]

                                delegate: Item {
                                    id: swOpt
                                    required property var modelData
                                    readonly property string curStyle: (typeof bridge !== "undefined" && bridge.alttabStyle === "stage") ? "stage" : "grid"
                                    readonly property bool selected: curStyle === modelData.style
                                    Layout.fillWidth: true
                                    implicitHeight: swInnerCol.implicitHeight
                                    height: implicitHeight

                                    ColumnLayout {
                                        id: swInnerCol
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        spacing: 6

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 92
                                            radius: 10
                                            color: root.isDark ? "#131722" : "#DCE5F0"
                                            border.color: swOpt.selected ? root.acc.primary : root.pal.borderHairline
                                            border.width: swOpt.selected ? 2 : 1
                                            clip: true

                                            Grid {
                                                visible: swOpt.modelData.style === "grid"
                                                anchors.centerIn: parent
                                                columns: 3
                                                spacing: 6

                                                Repeater {
                                                    model: 6
                                                    delegate: Rectangle {
                                                        required property int index
                                                        width: 48
                                                        height: 28
                                                        radius: 5
                                                        color: index === 1
                                                               ? root.acc.selected_tint
                                                               : (root.isDark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08))
                                                        border.color: index === 1
                                                                      ? root.acc.primary
                                                                      : (root.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.12))
                                                        border.width: index === 1 ? 1.5 : 1
                                                    }
                                                }
                                            }

                                            Item {
                                                visible: swOpt.modelData.style === "stage"
                                                anchors.fill: parent

                                                Rectangle {
                                                    x: 16; y: 22; width: 46; height: 32; radius: 6; opacity: 0.55
                                                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07)
                                                    border.color: root.pal.borderHairline; border.width: 1
                                                }
                                                Rectangle {
                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    y: 14; width: 76; height: 48; radius: 7
                                                    color: root.acc.selected_tint
                                                    border.color: root.acc.primary; border.width: 1.5
                                                }
                                                Rectangle {
                                                    x: parent.width - 62; y: 22; width: 46; height: 32; radius: 6; opacity: 0.55
                                                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07)
                                                    border.color: root.pal.borderHairline; border.width: 1
                                                }
                                                Row {
                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    anchors.bottom: parent.bottom
                                                    anchors.bottomMargin: 10
                                                    spacing: 5
                                                    Repeater {
                                                        model: 5
                                                        delegate: Rectangle {
                                                            required property int index
                                                            width: 8; height: 8; radius: 4
                                                            color: index === 2 ? root.acc.primary : (root.isDark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(0, 0, 0, 0.20))
                                                        }
                                                    }
                                                }
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: if (typeof bridge !== "undefined") bridge.setAlttabStyle(swOpt.modelData.style)
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6

                                            Rectangle {
                                                width: 12
                                                height: 12
                                                radius: 6
                                                color: swOpt.selected ? root.acc.primary : "transparent"
                                                border.color: swOpt.selected ? root.acc.primary : root.pal.textSecondary
                                                border.width: 1.5
                                            }

                                            Text {
                                                text: swOpt.modelData.label
                                                color: swOpt.selected ? root.pal.textPrimary : root.pal.textSecondary
                                                font.pixelSize: Theme.sp(12)
                                                font.weight: swOpt.selected ? Font.DemiBold : Font.Normal
                                            }

                                            Text {
                                                text: "· " + swOpt.modelData.hint
                                                color: root.pal.textSecondary
                                                font.pixelSize: Theme.sp(10)
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }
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
}
