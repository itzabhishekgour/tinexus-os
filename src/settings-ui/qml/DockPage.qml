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
    readonly property bool curAutoHide: (typeof bridge !== "undefined") ? bridge.dockAutoHide : false
    readonly property bool curHoverTitle: (typeof bridge === "undefined") ? true : bridge.dockShowHoverTitle
    readonly property bool curRunningIndicators: (typeof bridge === "undefined") ? true : bridge.dockShowRunningIndicators

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        readonly property int sliderWidth: Math.max(110, Math.min(176, Math.round(width * 0.27)))

        Item { height: 2 }

        // ── Live RestInTray Miniature Preview ──────────────────────────────
        Rectangle {
            id: previewContainer
            Layout.fillWidth: true
            height: Math.round(134 * Math.max(1.0, Theme.fontScale * 0.92))
            radius: 12
            color: root.pal.bgCard
            border.color: root.pal.borderHairline
            border.width: 1
            clip: true

            readonly property real previewScale: Math.max(0.75, Math.min(1.16, iconSizeSlider._liveValue / 48.0))

            // Subtle Tinexus wallpaper-inspired backdrop inside preview frame
            Rectangle {
                anchors.fill: parent
                radius: 12
                opacity: root.isDark ? 0.30 : 0.20
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: Qt.darker(root.acc.primary, 1.35) }
                    GradientStop { position: 0.55; color: root.acc.primary }
                    GradientStop { position: 1.0; color: Qt.darker(root.acc.hover, 1.25) }
                }
            }

            // Status hint chip matching current Auto-Hide setting
            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 10
                height: 22
                width: statusHint.implicitWidth + 16
                radius: 11
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1

                Text {
                    id: statusHint
                    anchors.centerIn: parent
                    text: root.curAutoHide ? "Auto-hides when idle" : "Auto-shows when minimized"
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(10)
                    font.weight: Font.Medium
                }
            }

            // Miniature RestInTray Floating Glass Capsule (matches DockBar.qml)
            Rectangle {
                id: previewCapsule
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 14
                width: previewRow.implicitWidth + 18
                height: Math.round(32 * previewContainer.previewScale + 12)
                radius: Math.round(height * 0.34)
                color: root.isDark ? Qt.rgba(0.11, 0.11, 0.13, 0.86) : Qt.rgba(0.98, 0.98, 0.99, 0.92)
                border.color: root.pal.borderHairline
                border.width: 1

                Row {
                    id: previewRow
                    anchors.centerIn: parent
                    spacing: 7

                    Repeater {
                        model: [
                            { iconId: "utilities-terminal", title: "Terminal — bash", badge: 0, hovered: true },
                            { iconId: "tinexus-files",      title: "Files",           badge: 2, hovered: false },
                            { iconId: "tinexus-monitor",    title: "Monitor",         badge: 0, hovered: false }
                        ]

                        delegate: Item {
                            readonly property real chipDim: Math.round(28 * previewContainer.previewScale)
                            readonly property real iconDim: Math.max(16, Math.round(chipDim * 0.64))
                            width: chipDim + 4
                            height: chipDim

                            // Miniature single-instance hover tooltip (toggled by Show Title on Hover)
                            Rectangle {
                                visible: modelData.hovered && root.curHoverTitle
                                x: Math.round((parent.width - width) * 0.5)
                                y: -26
                                width: hoverTitleText.implicitWidth + 14
                                height: 20
                                radius: 7
                                color: root.pal.bgCard
                                border.color: root.pal.borderHairline
                                border.width: 1
                                z: 5

                                Text {
                                    id: hoverTitleText
                                    anchors.centerIn: parent
                                    text: modelData.title
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(10)
                                    font.weight: Font.Medium
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: Math.round(chipDim * 0.30)
                                color: modelData.hovered
                                       ? root.pal.hoverFill
                                       : (root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04))
                                border.color: modelData.hovered ? root.acc.primary : root.pal.borderHairline
                                border.width: 1

                                Image {
                                    width: iconDim
                                    height: iconDim
                                    anchors.centerIn: parent
                                    source: "image://tinexus/" + modelData.iconId
                                    sourceSize.width: Math.round(iconDim * 2)
                                    sourceSize.height: Math.round(iconDim * 2)
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                }

                                // Grouped window count badge (matches DockBar.qml)
                                Rectangle {
                                    visible: modelData.badge > 1 && root.curRunningIndicators
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.topMargin: -4
                                    anchors.rightMargin: -4
                                    width: 15
                                    height: 15
                                    radius: 7.5
                                    color: root.acc.primary
                                    border.color: root.isDark ? "#191816" : "#FFFFFF"
                                    border.width: 1.5

                                    Text {
                                        anchors.centerIn: parent
                                        text: String(modelData.badge)
                                        color: root.acc.btn_text
                                        font.pixelSize: 9
                                        font.weight: Font.Bold
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Section 1: Appearance ──────────────────────────────────────────
        Text {
            text: "Appearance"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: sizeCol.implicitHeight

            ColumnLayout {
                id: sizeCol
                anchors.fill: parent
                spacing: 0

                // Tray Icon Size (36px - 72px)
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
                                text: "Tray Size"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: "Minimized icon size (36–72 px)"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Text {
                                visible: pageColumn.width >= 480
                                text: "Small"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(10)
                            }

                            TinexusSlider {
                                id: iconSizeSlider
                                Layout.preferredWidth: pageColumn.sliderWidth
                                width: pageColumn.sliderWidth
                                from: 36
                                to: 72
                                stepSize: 2
                                value: typeof bridge !== "undefined" ? bridge.dockIconSize : 48
                                onPressedChanged: if (typeof bridge !== "undefined") bridge.setDockIconSizeDragging(pressed)
                                onMoved: (val) => { if (typeof bridge !== "undefined") bridge.previewDockIconSize(Math.round(val)) }
                                onReleased: (val) => { if (typeof bridge !== "undefined") bridge.setDockIconSize(Math.round(val)) }
                            }

                            Text {
                                visible: pageColumn.width >= 480
                                text: "Large"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(10)
                            }

                            Text {
                                Layout.preferredWidth: 44
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(iconSizeSlider._liveValue) + " px"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(11)
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
        }

        // ── Section 2: Behavior ────────────────────────────────────────────
        Text {
            text: "Behavior"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: behCol.implicitHeight

            ColumnLayout {
                id: behCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Auto-Hide Tray"
                    subtitle: "Hide tray after idle and reveal at bottom edge"
                    showSeparator: true

                    TinexusSwitch {
                        checked: root.curAutoHide
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockAutoHide(val) }
                    }
                }

                TinexusSettingRow {
                    title: "Show Title on Hover"
                    subtitle: "Display window title tooltip above hovered icons"
                    showSeparator: true

                    TinexusSwitch {
                        checked: root.curHoverTitle
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockShowHoverTitle(val) }
                    }
                }

                TinexusSettingRow {
                    title: "Show Running Indicators"
                    subtitle: "Display open-window badges on tray icons"
                    showSeparator: false

                    TinexusSwitch {
                        checked: root.curRunningIndicators
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setDockShowRunningIndicators(val) }
                    }
                }
            }
        }

        // ── Reset to Defaults ──────────────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2

            Item { Layout.fillWidth: true }

            TinexusButton {
                text: "Restore Defaults"
                onClicked: if (typeof bridge !== "undefined") bridge.resetDockDefaults()
            }
        }

        Item { height: 14 }
    }
}
