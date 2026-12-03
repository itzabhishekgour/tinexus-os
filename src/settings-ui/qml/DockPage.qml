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

        // ── Live RestInTray Miniature Preview ──────────────────────────────
        Rectangle {
            id: previewContainer
            Layout.fillWidth: true
            height: 126
            radius: 12
            color: root.pal.bgCard
            border.color: root.pal.borderHairline
            border.width: 1
            clip: true

            // Subtle Tinexus gradient backdrop behind preview tray
            Rectangle {
                anchors.fill: parent
                radius: 12
                opacity: root.isDark ? 0.34 : 0.24
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: Qt.darker(root.acc.primary, 1.4) }
                    GradientStop { position: 0.5; color: root.acc.primary }
                    GradientStop { position: 1.0; color: Qt.darker(root.acc.hover, 1.3) }
                }
            }

            readonly property real previewScale: typeof bridge !== "undefined"
                ? Math.max(0.65, Math.min(1.15, bridge.dockIconSize / 48.0))
                : 1.0

            // Top-right badge indicating dynamic RestInTray behavior
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 10
                height: 20
                width: hintText.implicitWidth + 14
                radius: 10
                color: root.pal.glassTint
                border.color: root.pal.borderHairline
                border.width: 1

                Text {
                    id: hintText
                    anchors.centerIn: parent
                    text: "RestInTray · Auto-Shows When Minimized"
                    color: root.pal.textPrimary
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
            }

            // Miniature RestInTray Glass Capsule
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 14
                width: previewRow.implicitWidth + 20
                height: Math.round(30 * parent.previewScale + 12)
                radius: Math.round(height * 0.34)
                color: root.pal.glassTint
                border.color: root.pal.borderHairline
                border.width: 1

                Row {
                    id: previewRow
                    anchors.centerIn: parent
                    spacing: 6

                    Repeater {
                        model: [
                            { label: "Terminal — bash",   color: "#2ECC6A", active: true },
                            { label: "Files — Projects",  color: "#38bdf8", active: false },
                            { label: "Monitor",           color: "#818cf8", active: false }
                        ]

                        delegate: Rectangle {
                            readonly property real previewScale: previewContainer.previewScale
                            readonly property bool showLabels: typeof bridge === "undefined" || bridge.dockShowIndicators
                            readonly property real chipH: Math.round(24 * previewScale)
                            width: showLabels ? chipRow.implicitWidth + 14 : chipH + 4
                            height: chipH
                            radius: Math.round(chipH * 0.30)
                            color: modelData.active ? root.pal.hoverFill : (root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04))
                            border.color: modelData.active ? root.acc.primary : root.pal.borderHairline
                            border.width: 1

                            Row {
                                id: chipRow
                                anchors.centerIn: parent
                                spacing: 5

                                Rectangle {
                                    width: Math.round(chipH * 0.58)
                                    height: width
                                    radius: Math.round(width * 0.28)
                                    color: modelData.color
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Text {
                                    visible: showLabels
                                    text: modelData.label
                                    color: root.pal.textPrimary
                                    font.pixelSize: Math.max(9, Math.round(10 * root.previewScale))
                                    font.weight: Font.Medium
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }
                }
            }
        }

        Text {
            text: "RESTINTRAY APPEARANCE"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Card 1: Size & Hover Magnification ────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: sizeCol.implicitHeight

            ColumnLayout {
                id: sizeCol
                anchors.fill: parent
                spacing: 0

                // Dock Icon Size (36px - 72px)
                Item {
                    Layout.fillWidth: true
                    height: 54

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: "RestInTray Pill Size"
                                color: root.pal.textPrimary
                                font.pixelSize: 13
                            }
                            Text {
                                text: "Adjust minimized window pill height (36 px – 72 px scale)"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Text {
                                text: "Small"
                                color: root.pal.textSecondary
                                font.pixelSize: 10
                            }

                            TinexusSlider {
                                id: iconSizeSlider
                                width: 170
                                from: 36
                                to: 72
                                stepSize: 2
                                value: typeof bridge !== "undefined" ? bridge.dockIconSize : 48
                                onPressedChanged: if (typeof bridge !== "undefined") bridge.setDockIconSizeDragging(pressed)
                                onMoved: (val) => { if (typeof bridge !== "undefined") bridge.previewDockIconSize(Math.round(val)) }
                                onReleased: (val) => { if (typeof bridge !== "undefined") bridge.setDockIconSize(Math.round(val)) }
                            }

                            Text {
                                text: "Large"
                                color: root.pal.textSecondary
                                font.pixelSize: 10
                            }

                            Text {
                                width: 42
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(iconSizeSlider._liveValue) + " px"
                                color: root.pal.textPrimary
                                font.pixelSize: 11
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

                // Hover Magnification Toggle
                TinexusSettingRow {
                    title: "Hover Pill Lift"
                    subtitle: "Subtly elevate minimized window pills when hovering with the pointer"
                    showSeparator: true

                    TinexusSwitch {
                        checked: typeof bridge !== "undefined" ? bridge.dockMagnification : true
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockMagnification(val) }
                    }
                }

                // Magnification Scale Slider (1.0x - 1.8x)
                Item {
                    Layout.fillWidth: true
                    height: 54

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                text: "Magnification Scale"
                                color: (typeof bridge === "undefined" || bridge.dockMagnification) ? root.pal.textPrimary : root.pal.textSecondary
                                font.pixelSize: 13
                            }
                            Text {
                                text: "Peak icon zoom factor (1.0x – 1.8x)"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Text {
                                text: "1.0x"
                                color: root.pal.textSecondary
                                font.pixelSize: 10
                                opacity: (typeof bridge === "undefined" || bridge.dockMagnification) ? 0.9 : 0.45
                            }

                            TinexusSlider {
                                id: magnifyScaleSlider
                                width: 170
                                from: 1.0
                                to: 1.8
                                stepSize: 0.05
                                enabled: typeof bridge === "undefined" || bridge.dockMagnification
                                value: typeof bridge !== "undefined" ? bridge.dockMagnifyScale : 1.38
                                onPressedChanged: if (typeof bridge !== "undefined") bridge.setDockMagnifyScaleDragging(pressed)
                                onMoved: (val) => { if (typeof bridge !== "undefined") bridge.previewDockMagnifyScale(val) }
                                onReleased: (val) => { if (typeof bridge !== "undefined") bridge.setDockMagnifyScale(val) }
                            }

                            Text {
                                text: "1.8x"
                                color: root.pal.textSecondary
                                font.pixelSize: 10
                                opacity: (typeof bridge === "undefined" || bridge.dockMagnification) ? 0.9 : 0.45
                            }

                            Text {
                                width: 42
                                horizontalAlignment: Text.AlignRight
                                text: Number(magnifyScaleSlider._liveValue).toFixed(2) + "x"
                                color: (typeof bridge === "undefined" || bridge.dockMagnification) ? root.pal.textPrimary : root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }

        Text {
            text: "BEHAVIOR"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Card 2: Dock Behavior Toggles ──────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: behCol.implicitHeight

            ColumnLayout {
                id: behCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Compact When Idle"
                    subtitle: "Keep RestInTray completely hidden with zero exclusive zone when empty"
                    showSeparator: true

                    TinexusSwitch {
                        checked: typeof bridge !== "undefined" ? bridge.dockAutoHide : false
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockAutoHide(val) }
                    }
                }

                TinexusSettingRow {
                    title: "Show Window Titles in RestInTray"
                    subtitle: "Display window title labels alongside application icons inside each pill"
                    showSeparator: false

                    TinexusSwitch {
                        checked: typeof bridge !== "undefined" ? bridge.dockShowIndicators : true
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockShowIndicators(val) }
                    }
                }
            }
        }

        // ── Reset to Defaults Button ───────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2

            Item { Layout.fillWidth: true }

            TinexusButton {
                text: "Restore RestInTray Defaults"
                onClicked: if (typeof bridge !== "undefined") bridge.resetDockDefaults()
            }
        }

        Item { height: 14 }
    }
}
