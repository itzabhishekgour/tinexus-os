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

    readonly property int curVolume: (typeof bridge !== "undefined") ? bridge.volume : 75
    readonly property bool curMuted: (typeof bridge !== "undefined") ? bridge.muted : false
    readonly property int curInVolume: (typeof bridge !== "undefined") ? bridge.inputVolume : 75
    readonly property bool curInMuted: (typeof bridge !== "undefined") ? bridge.inputMuted : false
    readonly property var curOutDevs: (typeof bridge !== "undefined" && bridge.outputDevices && bridge.outputDevices.length > 0)
                                      ? bridge.outputDevices : ["Default Audio Output"]
    readonly property bool curHasOutDevs: (typeof bridge !== "undefined" && bridge.hasOutputDevices !== undefined)
                                          ? Boolean(bridge.hasOutputDevices)
                                          : (curOutDevs.length > 0 && curOutDevs[0] !== "Default Audio Output" && curOutDevs[0] !== "No Audio Output Devices Available")
    readonly property var curInDevs: (typeof bridge !== "undefined" && bridge.inputDevices && bridge.inputDevices.length > 0)
                                     ? bridge.inputDevices : ["No Audio Input Devices Available"]
    readonly property bool curHasInDevs: (typeof bridge !== "undefined" && bridge.hasInputDevices !== undefined)
                                         ? Boolean(bridge.hasInputDevices)
                                         : (curInDevs.length > 0 && curInDevs[0] !== "No Audio Input Devices Available")

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 8

        readonly property int comboWidth: Math.max(136, Math.min(220, Math.round(width * 0.38)))
        readonly property int sliderWidth: Math.max(112, Math.min(184, Math.round(width * 0.30)))

        Item { height: 2 }

        // ── Section 1: Output ───────────────────────────────────────────
        Text {
            text: "Output"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: outputCol.implicitHeight

            ColumnLayout {
                id: outputCol
                anchors.fill: parent
                spacing: 0

                // Row 1: Output Volume
                Item {
                    Layout.fillWidth: true
                    height: Math.round(44 * Math.max(1.0, Theme.fontScale))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Output Volume"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Layout.minimumWidth: 100
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Image {
                                width: 15
                                height: 15
                                sourceSize: Qt.size(15, 15)
                                source: "image://tinexus/"
                                        + (root.curMuted ? "audio-volume-muted-symbolic" : "audio-volume-low-symbolic")
                                        + "?color=" + encodeURIComponent(root.curMuted ? root.pal.error : root.pal.textSecondary)
                                fillMode: Image.PreserveAspectFit
                                opacity: 0.82
                            }

                            TinexusSlider {
                                id: volumeSlider
                                width: pageColumn.sliderWidth
                                Layout.preferredWidth: pageColumn.sliderWidth
                                from: 0
                                to: 100
                                value: root.curVolume
                                onMoved: (val) => {
                                    if (typeof bridge !== "undefined") bridge.setVolume(Math.round(val))
                                }
                            }

                            Image {
                                width: 15
                                height: 15
                                sourceSize: Qt.size(15, 15)
                                source: "image://tinexus/audio-volume-high-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                fillMode: Image.PreserveAspectFit
                                opacity: 0.88
                            }

                            Text {
                                Layout.preferredWidth: 42
                                horizontalAlignment: Text.AlignRight
                                text: root.curMuted ? "Muted" : (Math.round(volumeSlider._liveValue) + "%")
                                color: root.curMuted ? root.pal.error : root.pal.textSecondary
                                font.pixelSize: Theme.sp(12)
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

                TinexusSettingRow {
                    title: "Mute Output"
                    subtitle: "Silence all speaker and headphone audio"
                    showSeparator: true

                    TinexusSwitch {
                        checked: root.curMuted
                        onToggled: (val) => {
                            if (typeof bridge !== "undefined") bridge.setMuted(val)
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Output Device"
                    subtitle: "Choose speakers or headphones"
                    showSeparator: false

                    TinexusComboBox {
                        width: pageColumn.comboWidth
                        Layout.preferredWidth: pageColumn.comboWidth
                        model: root.curOutDevs
                        currentIndex: typeof bridge !== "undefined" ? bridge.currentOutputIndex : 0
                        enabled: root.curHasOutDevs
                        onActivated: (index) => {
                            if (typeof bridge !== "undefined") bridge.setOutputDevice(index)
                        }
                    }
                }
            }
        }

        // ── Section 2: Input ────────────────────────────────────────────
        Text {
            text: "Input"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 8
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: inputCol.implicitHeight

            ColumnLayout {
                id: inputCol
                anchors.fill: parent
                spacing: 0

                // Row 1: Input Volume
                Item {
                    Layout.fillWidth: true
                    height: Math.round(44 * Math.max(1.0, Theme.fontScale))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Input Volume"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Layout.minimumWidth: 100
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Image {
                                width: 15
                                height: 15
                                sourceSize: Qt.size(15, 15)
                                source: "image://tinexus/"
                                        + (root.curInMuted ? "microphone-sensitivity-muted-symbolic" : "audio-input-microphone-symbolic")
                                        + "?color=" + encodeURIComponent(root.curInMuted ? root.pal.error : root.pal.textSecondary)
                                fillMode: Image.PreserveAspectFit
                                opacity: 0.85
                            }

                            TinexusSlider {
                                id: inputSlider
                                width: pageColumn.sliderWidth
                                Layout.preferredWidth: pageColumn.sliderWidth
                                from: 0
                                to: 100
                                value: root.curInVolume
                                enabled: !root.curInMuted
                                onMoved: (val) => {
                                    if (typeof bridge !== "undefined") bridge.setInputVolume(Math.round(val))
                                }
                            }

                            Item {
                                Layout.preferredWidth: 15
                                Layout.preferredHeight: 15
                            }

                            Text {
                                Layout.preferredWidth: 42
                                horizontalAlignment: Text.AlignRight
                                text: root.curInMuted ? "Muted" : (Math.round(inputSlider._liveValue) + "%")
                                color: root.curInMuted ? root.pal.error : root.pal.textSecondary
                                font.pixelSize: Theme.sp(12)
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

                TinexusSettingRow {
                    title: "Mute Microphone"
                    subtitle: "Turn off microphone input"
                    showSeparator: true

                    TinexusSwitch {
                        checked: root.curInMuted
                        onToggled: (val) => {
                            if (typeof bridge !== "undefined") bridge.setInputMuted(val)
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Input Device"
                    subtitle: "Choose microphone input source"
                    showSeparator: false

                    TinexusComboBox {
                        width: pageColumn.comboWidth
                        Layout.preferredWidth: pageColumn.comboWidth
                        model: root.curInDevs
                        currentIndex: typeof bridge !== "undefined" ? bridge.currentInputIndex : 0
                        enabled: root.curHasInDevs
                        onActivated: (index) => {
                            if (typeof bridge !== "undefined") bridge.setInputDevice(index)
                        }
                    }
                }
            }
        }

        // ── Section 3: System Sounds ────────────────────────────────────
        Text {
            text: "System Sounds"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 8
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: effectsCol.implicitHeight

            ColumnLayout {
                id: effectsCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Sound Preview"
                    subtitle: "Test notification, device, and alert chimes"
                    showSeparator: true

                    RowLayout {
                        spacing: 6

                        TinexusComboBox {
                            id: soundPreviewBox
                            width: Math.max(84, Math.min(156, pageColumn.comboWidth - 62))
                            Layout.preferredWidth: Math.max(84, Math.min(156, pageColumn.comboWidth - 62))
                            model: ["Notification", "Device Connected", "Phone Connected", "Charger Connected", "Error Alert"]
                        }

                        TinexusButton {
                            text: "Play"
                            primary: true
                            implicitWidth: 50
                            Layout.preferredWidth: 50
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.playSoundPreview(soundPreviewBox.currentIndex)
                                }
                            }
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Audio Devices"
                    subtitle: "Scan again for connected speakers or microphones"
                    showSeparator: false

                    TinexusButton {
                        text: "Refresh"
                        onClicked: if (typeof bridge !== "undefined") bridge.refreshAudioDevices()
                    }
                }
            }
        }

        Item { height: 10 }
    }
}
