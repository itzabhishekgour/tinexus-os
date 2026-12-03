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

    ColumnLayout {
        width: Math.min(parent.width - 48, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 4 }

        // Section Title: Appearance
        Text {
            text: "APPEARANCE"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card 1: Theme Mode (Light / Dark / Auto) ─────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: themeCol.implicitHeight + 28

            ColumnLayout {
                id: themeCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                RowLayout {
                    spacing: 24
                    Layout.alignment: Qt.AlignHCenter

                    // Light Mode Preview
                    ColumnLayout {
                        spacing: 6
                        Rectangle {
                            width: 88
                            height: 56
                            radius: 8
                            color: "#F4F3EF"
                            border.color: bridge.themeMode === "Light" ? root.acc.primary : root.pal.borderHairline
                            border.width: bridge.themeMode === "Light" ? 2 : 1

                            Rectangle {
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                height: 12
                                radius: 8
                                color: "#EAE8E2"
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: bridge.setThemeMode("Light")
                            }
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Light"
                            color: bridge.themeMode === "Light" ? root.pal.textPrimary : root.pal.textSecondary
                            font.pixelSize: 12
                            font.weight: bridge.themeMode === "Light" ? Font.Medium : Font.Normal
                        }
                    }

                    // Dark Mode Preview
                    ColumnLayout {
                        spacing: 6
                        Rectangle {
                            width: 88
                            height: 56
                            radius: 8
                            color: "#191816"
                            border.color: bridge.themeMode === "Dark" ? root.acc.primary : root.pal.borderHairline
                            border.width: bridge.themeMode === "Dark" ? 2 : 1

                            Rectangle {
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                height: 12
                                radius: 8
                                color: "#22211E"
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: bridge.setThemeMode("Dark")
                            }
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Dark"
                            color: bridge.themeMode === "Dark" ? root.pal.textPrimary : root.pal.textSecondary
                            font.pixelSize: 12
                            font.weight: bridge.themeMode === "Dark" ? Font.Medium : Font.Normal
                        }
                    }

                    // Auto Mode Preview
                    ColumnLayout {
                        spacing: 6
                        Rectangle {
                            width: 88
                            height: 56
                            radius: 8
                            border.color: bridge.themeMode === "Auto" ? root.acc.primary : root.pal.borderHairline
                            border.width: bridge.themeMode === "Auto" ? 2 : 1
                            clip: true

                            Row {
                                anchors.fill: parent
                                Rectangle { width: 44; height: 56; color: "#F4F3EF" }
                                Rectangle { width: 44; height: 56; color: "#191816" }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: bridge.setThemeMode("Auto")
                            }
                        }

                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Auto"
                            color: bridge.themeMode === "Auto" ? root.pal.textPrimary : root.pal.textSecondary
                            font.pixelSize: 12
                            font.weight: bridge.themeMode === "Auto" ? Font.Medium : Font.Normal
                        }
                    }
                }
            }
        }

        // Section Title: Accent Color
        Text {
            text: "ACCENT COLOR"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card 2: Tinexus 6-Swatch Accent Palette ───────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: accentCol.implicitHeight + 28

            ColumnLayout {
                id: accentCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    spacing: 18
                    Layout.alignment: Qt.AlignHCenter

                    Repeater {
                        model: Theme.swatches
                        delegate: ColumnLayout {
                            spacing: 5
                            readonly property var sw: root.isDark ? modelData.dark : modelData.light
                            readonly property bool isSelected: bridge.accentIndex === index

                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                width: 30
                                height: 30
                                radius: 15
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
                                    onClicked: bridge.setAccentIndex(index)
                                }
                            }

                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: modelData.name
                                color: isSelected ? root.pal.textPrimary : root.pal.textSecondary
                                font.pixelSize: 10
                                font.weight: isSelected ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                }
            }
        }

        // Section Title: Wallpaper
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6

            Text {
                text: "WALLPAPER"
                color: root.pal.textSecondary
                font.pixelSize: 11
                font.weight: Font.Medium
            }

            Item { Layout.fillWidth: true }

            TinexusButton {
                text: "Choose Image..."
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        bridge.pickWallpaperFile()
                    }
                }
            }
        }

        // ── Grouped Card 3: Wallpaper Picker ──────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: wallCol.implicitHeight + 28

            ColumnLayout {
                id: wallCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                GridLayout {
                    Layout.fillWidth: true
                    columns: 4
                    columnSpacing: 12
                    rowSpacing: 12

                    Repeater {
                        model: typeof bridge !== "undefined" ? bridge.wallpapers : []

                        delegate: Rectangle {
                            id: wallpaperTile
                            Layout.fillWidth: true
                            Layout.preferredHeight: 82
                            radius: 8
                            readonly property bool isSelected: typeof bridge !== "undefined" && bridge.wallpaperIndex === index
                            readonly property bool isDynPair: modelData.isDynamic === true && modelData.lightPath && modelData.darkPath
                            border.color: isSelected ? root.acc.primary : root.pal.borderHairline
                            border.width: isSelected ? 2 : 1
                            color: modelData.previewColor || root.pal.bgSidebar
                            clip: true

                            // Base layer: Dark variant for dynamic pairs (also visible behind Canvas while loading),
                            // or standalone static image
                            Image {
                                anchors.fill: parent
                                source: wallpaperTile.isDynPair
                                    ? ("file://" + modelData.darkPath)
                                    : (modelData.path ? ("file://" + modelData.path) : "")
                                sourceSize.width: 320
                                sourceSize.height: 180
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: false
                                cache: true
                            }

                            // Crisp diagonal split preview (Daylight top-left / Dusk bottom-right)
                            Canvas {
                                id: splitCanvas
                                anchors.fill: parent
                                visible: wallpaperTile.isDynPair
                                readonly property string lightUrl: wallpaperTile.isDynPair ? ("file://" + modelData.lightPath) : ""

                                function reloadLight() {
                                    if (lightUrl.length > 0) {
                                        loadImage(lightUrl);
                                    }
                                }

                                Component.onCompleted: reloadLight()
                                onLightUrlChanged: reloadLight()
                                onImageLoaded: requestPaint()
                                onWidthChanged: if (width > 0) requestPaint()
                                onHeightChanged: if (height > 0) requestPaint()

                                onPaint: {
                                    var ctx = getContext("2d");
                                    ctx.clearRect(0, 0, width, height);
                                    if (lightUrl.length === 0 || !isImageLoaded(lightUrl)) {
                                        return;
                                    }
                                    var w = width;
                                    var h = height;
                                    var topCut = w * 0.60;
                                    var botCut = w * 0.40;

                                    ctx.save();
                                    ctx.beginPath();
                                    ctx.moveTo(0, 0);
                                    ctx.lineTo(topCut, 0);
                                    ctx.lineTo(botCut, h);
                                    ctx.lineTo(0, h);
                                    ctx.closePath();
                                    ctx.clip();
                                    // PreserveAspectCrop geometry matching full tile
                                    ctx.drawImage(lightUrl, 0, 0, w, h);
                                    ctx.restore();

                                    // Crisp diagonal divider hairline between Daylight & Dusk
                                    ctx.save();
                                    ctx.beginPath();
                                    ctx.moveTo(topCut, 0);
                                    ctx.lineTo(botCut, h);
                                    ctx.strokeStyle = "rgba(255, 255, 255, 0.55)";
                                    ctx.lineWidth = 1.5;
                                    ctx.stroke();
                                    ctx.restore();
                                }
                            }

                            // Dynamic Pair pill badge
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

                            // Bottom gradient scrim for text readability
                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 26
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
                                color: "#ffffff"
                                font.pixelSize: 11
                                font.weight: isSelected ? Font.Bold : Font.Medium
                                elide: Text.ElideRight
                                width: parent.width - 8
                                horizontalAlignment: Text.AlignHCenter
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined") {
                                        bridge.setSelectedWallpaperIndex(index);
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
