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

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── Section 1: Theme ────────────────────────────────────────────
        Text {
            text: "Theme"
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
                            { mode: "Light", label: "Light" },
                            { mode: "Dark",  label: "Dark"  },
                            { mode: "Auto",  label: "Auto"  }
                        ]

                        delegate: Item {
                            id: modeOpt
                            readonly property bool selected: root.curTheme.toLowerCase() === modelData.mode.toLowerCase()
                            Layout.fillWidth: true
                            implicitHeight: modeCol.implicitHeight
                            height: implicitHeight

                            ColumnLayout {
                                id: modeCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                spacing: 6

                                // Distinct mini-desktop preview frame so Light/Dark never blend into the page canvas
                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 70
                                    radius: 9
                                    color: modelData.mode === "Dark" ? "#101622" : "#C5DDF4"
                                    border.color: modeOpt.selected ? root.acc.primary : root.pal.borderHairline
                                    border.width: modeOpt.selected ? 2 : 1
                                    clip: true

                                    // Wallpaper Gradient + Live Selected Wallpaper Backdrop
                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: modeOpt.selected ? 2 : 1
                                        radius: 7
                                        clip: true

                                        gradient: Gradient {
                                            GradientStop {
                                                position: 0.0
                                                color: modelData.mode === "Dark" ? "#1D2C44" : "#9EC5EB"
                                            }
                                            GradientStop {
                                                position: 1.0
                                                color: modelData.mode === "Dark" ? "#0F1520" : "#EAE2D3"
                                            }
                                        }

                                        // Live selected wallpaper preview in Light / Dark cards
                                        Image {
                                            anchors.fill: parent
                                            visible: source.toString().length > 0 && status !== Image.Error
                                            source: modelData.mode === "Dark" ? root.activeDarkWall : root.activeLightWall
                                            sourceSize.width: 240
                                            sourceSize.height: 140
                                            fillMode: Image.PreserveAspectCrop
                                            asynchronous: true
                                            cache: true
                                        }

                                        // Mini Light Window (Light or Auto left side)
                                        Rectangle {
                                            visible: modelData.mode !== "Dark"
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

                                        // Auto Mode: Dynamic split diagonal showing Dark wallpaper + Dark window + Dark accent
                                        Canvas {
                                            visible: modelData.mode === "Auto"
                                            anchors.fill: parent
                                            readonly property string darkWallUrl: modelData.mode === "Auto" ? root.activeDarkWall : ""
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

                                                // Dark mini window half
                                                ctx.fillStyle = "#242320"
                                                ctx.strokeStyle = "#3E3B36"
                                                ctx.lineWidth = 1
                                                ctx.beginPath()
                                                ctx.roundedRect(12, 12, width - 24, height - 20, 5, 5)
                                                ctx.fill()
                                                ctx.stroke()

                                                // Dynamic accent pill inside dark half
                                                ctx.fillStyle = accentCol.toString()
                                                ctx.beginPath()
                                                ctx.roundedRect(width * 0.64, 20, 16, 6, 3, 3)
                                                ctx.fill()
                                                ctx.restore()

                                                // Crisp diagonal divider line
                                                ctx.beginPath()
                                                ctx.moveTo(width * 0.62, 0)
                                                ctx.lineTo(width * 0.38, height)
                                                ctx.strokeStyle = "rgba(255,255,255,0.65)"
                                                ctx.lineWidth = 1.2
                                                ctx.stroke()
                                            }
                                        }

                                        // Pure Dark Window mockup
                                        Rectangle {
                                            visible: modelData.mode === "Dark"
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

                                        // Mini Bottom Dock Pill
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            anchors.bottom: parent.bottom
                                            anchors.bottomMargin: 4
                                            width: Math.min(54, Math.round(parent.width * 0.44))
                                            height: 6
                                            radius: 3
                                            color: modelData.mode === "Dark"
                                                   ? Qt.rgba(0.15, 0.14, 0.13, 0.85)
                                                   : Qt.rgba(1, 1, 1, 0.78)
                                            border.color: modelData.mode === "Dark"
                                                          ? Qt.rgba(1, 1, 1, 0.18)
                                                          : Qt.rgba(0, 0, 0, 0.12)
                                            border.width: 1
                                        }

                                        // Hover overlay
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
                                        onClicked: if (typeof bridge !== "undefined") bridge.setThemeMode(modelData.mode)
                                    }
                                }

                                Text {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: modelData.label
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

        // ── Section 2: Accent & Typography ──────────────────────────────
        Text {
            text: "Accent & Text Size"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 10
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: styleCol.implicitHeight

            ColumnLayout {
                id: styleCol
                anchors.fill: parent
                spacing: 0

                // Row 1: Accent Color Swatches
                Item {
                    Layout.fillWidth: true
                    implicitHeight: accentWrap.implicitHeight + 22
                    height: implicitHeight

                    RowLayout {
                        id: accentWrap
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 110
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 2

                            Text {
                                text: "Accent Color"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: "Highlight color for buttons and selections"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Row {
                            spacing: Math.max(8, Math.min(12, Math.round((pageColumn.width - 320) * 0.04)))
                            Layout.alignment: Qt.AlignVCenter

                            Repeater {
                                model: Theme.swatches

                                delegate: Column {
                                    spacing: 3
                                    readonly property var sw: root.isDark ? modelData.dark : modelData.light
                                    readonly property bool isSelected: root.curAccentIdx === index

                                    Rectangle {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: 24
                                        height: 24
                                        radius: 12
                                        color: sw.primary
                                        border.color: isSelected ? root.pal.textPrimary : root.pal.borderHairline
                                        border.width: isSelected ? 2 : 1

                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 7
                                            height: 7
                                            radius: 3.5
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
                                        font.pixelSize: Theme.sp(9)
                                        font.weight: isSelected ? Font.DemiBold : Font.Normal
                                    }
                                }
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

                // Row 2: Text Size Selector
                TinexusSettingRow {
                    title: "Text Size"
                    subtitle: {
                        if (root.curFontIdx === 0) return "Compact reading size (90%)"
                        if (root.curFontIdx === 2) return "Easier reading size (112%)"
                        if (root.curFontIdx === 3) return "Maximum reading size (125%)"
                        return "Standard reading size (100%)"
                    }
                    showSeparator: true

                    Row {
                        spacing: 3

                        Repeater {
                            model: [
                                { idx: 0, label: "Small"   },
                                { idx: 1, label: "Default" },
                                { idx: 2, label: "Large"   },
                                { idx: 3, label: "Larger"  }
                            ]

                            delegate: Rectangle {
                                id: fontPill
                                readonly property bool active: root.curFontIdx === modelData.idx
                                width: Math.max(40, fontLbl.implicitWidth + 10)
                                height: 26
                                radius: 6
                                color: active
                                       ? root.acc.primary
                                       : (fontArea.pressed ? root.pal.pressedFill : (fontArea.containsMouse ? root.pal.hoverFill : root.pal.inputBg))
                                border.color: active ? root.acc.primary : root.pal.borderHairline
                                border.width: 1

                                Text {
                                    id: fontLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: fontPill.active ? root.acc.btn_text : root.pal.textPrimary
                                    font.pixelSize: Theme.sp(11)
                                    font.weight: fontPill.active ? Font.DemiBold : Font.Medium
                                }

                                MouseArea {
                                    id: fontArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (typeof bridge !== "undefined") bridge.setFontSizeIndex(modelData.idx)
                                }
                            }
                        }
                    }
                }

                // Row 3: Reduce Motion Toggle (writes `reduced_motion` live for comp & shell)
                TinexusSettingRow {
                    title: "Reduce Motion"
                    subtitle: "Use short fades instead of window and UI animations"
                    showSeparator: false

                    TinexusSwitch {
                        id: reduceMotionSwitch
                        checked: (typeof bridge !== "undefined" && bridge) ? bridge.reducedMotion : false
                        onToggled: (next) => { if (typeof bridge !== "undefined" && bridge) bridge.setReducedMotion(next) }
                    }
                }
            }
        }

        // ── Section 3: Wallpaper ────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 2
            Layout.topMargin: 10

            Text {
                text: "Wallpaper"
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(12)
                font.weight: Font.DemiBold
            }

            Item { Layout.fillWidth: true }

            TinexusButton {
                text: "Choose Image..."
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
                spacing: 10

                GridLayout {
                    Layout.fillWidth: true
                    columns: pageColumn.width < 490 ? 2 : (pageColumn.width < 590 ? 3 : 4)
                    columnSpacing: 10
                    rowSpacing: 10

                    Repeater {
                        model: (typeof bridge !== "undefined") ? bridge.wallpapers : []

                        delegate: Rectangle {
                            id: wallpaperTile
                            Layout.fillWidth: true
                            Layout.preferredHeight: 82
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
                                    ? root.fileUrlFromPath(modelData.darkPath)
                                    : (modelData.path ? root.fileUrlFromPath(modelData.path) : "")
                                sourceSize.width: 320
                                sourceSize.height: 180
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                cache: true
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
                                        text: "Broken image"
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
                                readonly property string lightUrl: wallpaperTile.isDynPair ? root.fileUrlFromPath(modelData.lightPath) : ""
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
                                    text: "Dynamic"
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
                                text: modelData.name
                                textFormat: Text.PlainText
                                color: "#ffffff"
                                font.pixelSize: Theme.sp(11)
                                font.weight: isSelected ? Font.Bold : Font.Medium
                                elide: Text.ElideRight
                                width: parent.width - 8
                                horizontalAlignment: Text.AlignHCenter
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: wallpaperTile.tileReady ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    if (wallpaperTile.tileReady && typeof bridge !== "undefined") {
                                        bridge.setSelectedWallpaperIndex(index)
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Wallpaper Fit Mode selector ─────────────────────────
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
                            text: "Display Mode"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(12)
                            font.weight: Font.Medium
                        }
                        Text {
                            text: "How the wallpaper scales to fit the screen"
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
                                { id: "fill",    label: "Fill"    },
                                { id: "fit",     label: "Fit"     },
                                { id: "center",  label: "Center"  },
                                { id: "tile",    label: "Tile"    },
                                { id: "stretch", label: "Stretch" }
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

        // ── Section: Window Switcher ────────────────────────────────────
        Item { height: 4 }

        Text {
            text: "Window Switcher"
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
                spacing: 10

                Text {
                    text: "Choose how Alt+Tab displays open windows. Changes apply immediately without restarting."
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(11)
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Repeater {
                        model: [
                            { style: "grid",  label: "Live grid",   hint: "Balanced grid of live previews" },
                            { style: "stage", label: "Jelly stage", hint: "Centered focus stage & icon strip" }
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
                                    height: 76
                                    radius: 10
                                    color: root.isDark ? "#131722" : "#DCE5F0"
                                    border.color: swOpt.selected ? root.acc.primary : root.pal.borderHairline
                                    border.width: swOpt.selected ? 2 : 1
                                    clip: true

                                    // Mini Live Grid schematic
                                    Grid {
                                        visible: swOpt.modelData.style === "grid"
                                        anchors.centerIn: parent
                                        columns: 3
                                        spacing: 6

                                        Repeater {
                                            model: 6
                                            delegate: Rectangle {
                                                required property int index
                                                width: 44
                                                height: 24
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

                                    // Mini Jelly Stage schematic
                                    Item {
                                        visible: swOpt.modelData.style === "stage"
                                        anchors.fill: parent

                                        Rectangle {
                                            x: 16; y: 18; width: 42; height: 28; radius: 6; opacity: 0.55
                                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07)
                                            border.color: root.pal.borderHairline; border.width: 1
                                        }
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            y: 12; width: 68; height: 40; radius: 7
                                            color: root.acc.selected_tint
                                            border.color: root.acc.primary; border.width: 1.5
                                        }
                                        Rectangle {
                                            x: parent.width - 58; y: 18; width: 42; height: 28; radius: 6; opacity: 0.55
                                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07)
                                            border.color: root.pal.borderHairline; border.width: 1
                                        }
                                        Row {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            anchors.bottom: parent.bottom
                                            anchors.bottomMargin: 8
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

        Item { height: 10 }
    }
}
