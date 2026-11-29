import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined" || bridge.themeMode !== "Light")

    ColumnLayout {
        width: Math.min(parent.width - 48, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 4 }

        // ── Live Dock Miniature Preview ────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            height: 126
            radius: 12
            color: Qt.rgba(0.16, 0.17, 0.21, 0.78)
            border.color: Qt.rgba(1, 1, 1, 0.11)
            border.width: 1
            clip: true

            // Subtle Tinexus gradient backdrop behind preview dock
            Rectangle {
                anchors.fill: parent
                radius: 12
                opacity: 0.34
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: "#0f172a" }
                    GradientStop { position: 0.5; color: typeof bridge !== "undefined" ? bridge.accentColor : "#0A84FF" }
                    GradientStop { position: 1.0; color: "#1e1b4b" }
                }
            }

            readonly property real previewScale: typeof bridge !== "undefined"
                ? Math.max(0.55, Math.min(1.0, bridge.dockIconSize / 64.0))
                : 0.75

            // Auto-hide state hint pill top-right
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 10
                height: 20
                width: hintText.implicitWidth + 14
                radius: 10
                color: Qt.rgba(0, 0, 0, 0.38)
                border.color: Qt.rgba(1, 1, 1, 0.14)
                border.width: 1

                Text {
                    id: hintText
                    anchors.centerIn: parent
                    text: (typeof bridge !== "undefined" && bridge.dockAutoHide) ? "Auto-Hide Active" : "Always Visible"
                    color: "#d1d5db"
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
            }

            // Miniature Dock Glass Capsule
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: (typeof bridge !== "undefined" && bridge.dockAutoHide) ? 6 : 14
                width: previewRow.implicitWidth + 24
                height: Math.round(30 * parent.previewScale + 14)
                radius: Math.round(height * 0.34)
                color: Qt.rgba(0.11, 0.13, 0.18, 0.78)
                border.color: Qt.rgba(1, 1, 1, 0.22)
                border.width: 1
                opacity: (typeof bridge !== "undefined" && bridge.dockAutoHide) ? 0.65 : 1.0

                Behavior on anchors.bottomMargin { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                Behavior on opacity { NumberAnimation { duration: 180 } }

                Row {
                    id: previewRow
                    anchors.centerIn: parent
                    spacing: 8

                    Repeater {
                        model: [
                            { color: "#38bdf8", running: true,  active: false, mag: 1.0 },
                            { color: "#818cf8", running: true,  active: true,  mag: (typeof bridge !== "undefined" && bridge.dockMagnification) ? Math.min(1.36, bridge.dockMagnifyScale) : 1.0 },
                            { color: "#34d399", running: false, active: false, mag: 1.0 },
                            { color: "#f59e0b", running: true,  active: false, mag: 1.0 },
                            { color: "#ec4899", running: false, active: false, mag: 1.0 }
                        ]

                        delegate: Item {
                            readonly property real cellBase: Math.round(28 * (typeof bridge !== "undefined" ? (bridge.dockIconSize / 48.0) : 1.0))
                            readonly property real cellSize: Math.min(44, cellBase * modelData.mag)
                            width: cellSize
                            height: cellBase + 8

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 6
                                width: parent.cellSize
                                height: parent.cellSize
                                radius: Math.round(width * 0.24)
                                color: modelData.color
                                border.color: Qt.rgba(1, 1, 1, 0.30)
                                border.width: 1
                            }

                            Rectangle {
                                visible: modelData.running && (typeof bridge === "undefined" || bridge.dockShowIndicators)
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                width: modelData.active ? 5 : 4
                                height: width
                                radius: width / 2.0
                                color: modelData.active ? "#ffffff" : Qt.rgba(1, 1, 1, 0.65)
                            }
                        }
                    }
                }
            }
        }

        Text {
            text: "SIZE & MAGNIFICATION"
            color: "#86868b"
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Card 1: Size & Hover Magnification ────────────────────────────
        MacCard {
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
                                text: "Dock Icon Size"
                                color: "#f5f5f7"
                                font.pixelSize: 13
                            }
                            Text {
                                text: "Adjust base icon size between 36 px and 72 px"
                                color: "#86868b"
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Text {
                                text: "Small"
                                color: "#86868b"
                                font.pixelSize: 10
                            }

                            MacSlider {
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
                                color: "#86868b"
                                font.pixelSize: 10
                            }

                            Text {
                                width: 42
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(iconSizeSlider._liveValue) + " px"
                                color: "#f5f5f7"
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
                        color: "#12ffffff"
                    }
                }

                // Hover Magnification Toggle
                MacSettingRow {
                    title: "Hover Magnification"
                    subtitle: "Smoothly enlarge Dock icons as the pointer sweeps across"
                    showSeparator: true

                    MacSwitch {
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
                                color: (typeof bridge === "undefined" || bridge.dockMagnification) ? "#f5f5f7" : "#86868b"
                                font.pixelSize: 13
                            }
                            Text {
                                text: "Peak icon zoom factor (1.0x – 1.8x)"
                                color: "#86868b"
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Text {
                                text: "1.0x"
                                color: "#86868b"
                                font.pixelSize: 10
                                opacity: (typeof bridge === "undefined" || bridge.dockMagnification) ? 0.9 : 0.45
                            }

                            MacSlider {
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
                                color: "#86868b"
                                font.pixelSize: 10
                                opacity: (typeof bridge === "undefined" || bridge.dockMagnification) ? 0.9 : 0.45
                            }

                            Text {
                                width: 42
                                horizontalAlignment: Text.AlignRight
                                text: Number(magnifyScaleSlider._liveValue).toFixed(2) + "x"
                                color: (typeof bridge === "undefined" || bridge.dockMagnification) ? "#f5f5f7" : "#86868b"
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }

        Text {
            text: "BEHAVIOR"
            color: "#86868b"
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Card 2: Dock Behavior Toggles ──────────────────────────────────
        MacCard {
            Layout.fillWidth: true
            implicitHeight: behCol.implicitHeight

            ColumnLayout {
                id: behCol
                anchors.fill: parent
                spacing: 0

                MacSettingRow {
                    title: "Automatically Hide and Show the Dock"
                    subtitle: "Slide the Dock off-screen until the pointer reaches the bottom edge"
                    showSeparator: true

                    MacSwitch {
                        checked: typeof bridge !== "undefined" ? bridge.dockAutoHide : false
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockAutoHide(val) }
                    }
                }

                MacSettingRow {
                    title: "Show Indicators for Open Applications"
                    subtitle: "Display luminous indicator dots beneath running applications"
                    showSeparator: false

                    MacSwitch {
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

            Rectangle {
                width: resetTxt.implicitWidth + 24
                height: 30
                radius: 8
                color: resetMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(1, 1, 1, 0.08)
                border.color: Qt.rgba(1, 1, 1, 0.14)
                border.width: 1

                Text {
                    id: resetTxt
                    anchors.centerIn: parent
                    text: "Restore Dock Defaults"
                    color: "#e5e7eb"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: resetMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (typeof bridge !== "undefined") bridge.resetDockDefaults()
                }
            }
        }

        Item { height: 14 }
    }
}
