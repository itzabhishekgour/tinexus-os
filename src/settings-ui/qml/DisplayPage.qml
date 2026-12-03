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

        // ── Monitor Graphic Preview ───────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            height: 124
            radius: 12
            color: root.pal.bgCard
            border.color: root.pal.borderHairline
            border.width: 1

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 5

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 110
                    height: 68
                    radius: 5
                    color: "#0a0a0e"
                    border.color: root.pal.borderHairline
                    border.width: 2

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 3
                        radius: 3
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: Qt.darker(root.acc.primary, 1.35) }
                            GradientStop { position: 0.5; color: root.acc.primary }
                            GradientStop { position: 1.0; color: root.acc.hover }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: typeof bridge !== "undefined" ? bridge.displayResolution : "1920 × 1080"
                            color: root.acc.btn_text
                            font.pixelSize: 10
                            font.bold: true
                        }
                    }
                }

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 28
                    height: 10
                    radius: 2
                    color: root.pal.borderHairline
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: (typeof bridge !== "undefined" && bridge.displaySubtitle.length > 0) ? bridge.displaySubtitle : "Primary Display"
                    color: root.pal.textSecondary
                    font.pixelSize: 11
                }
            }
        }

        Text {
            text: "RESOLUTION & COLOR"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card: Display Controls ────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: dispCol.implicitHeight

            ColumnLayout {
                id: dispCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Resolution"
                    subtitle: "Live DRM/KMS mode for " + (typeof bridge !== "undefined" ? bridge.displayConnector : "Primary Display")
                    showSeparator: true

                    TinexusComboBox {
                        id: resolutionBox
                        model: (typeof bridge !== "undefined" && bridge.availableResolutions.length > 0) ? bridge.availableResolutions : ["1920 × 1080"]
                        currentIndex: typeof bridge !== "undefined" ? bridge.currentResolutionIndex : 0
                        onActivated: (index) => bridge.setDisplayResolutionIndex(index)
                    }
                }

                TinexusSettingRow {
                    title: "Refresh Rate"
                    subtitle: "Output scanout frequency in Hz"
                    showSeparator: true

                    TinexusComboBox {
                        id: refreshBox
                        model: (typeof bridge !== "undefined" && bridge.availableRefreshRates.length > 0) ? bridge.availableRefreshRates : ["60 Hz"]
                        currentIndex: typeof bridge !== "undefined" ? bridge.currentRefreshIndex : 0
                        onActivated: (index) => bridge.setDisplayRefreshIndex(index)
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
                    title: "Display Scaling"
                    subtitle: "Fractional HiDPI Wayland output scaling"
                    showSeparator: true

                    TinexusComboBox {
                        model: ["100% (Native)", "125% (Balanced)", "150% (Sharp)", "200% (HiDPI)"]
                        currentIndex: bridge.displayScaleIndex
                        onActivated: (index) => bridge.setDisplayScaleIndex(index)
                    }
                }

                Item {
                    Layout.fillWidth: true
                    height: 48

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Text {
                            text: "Screen Brightness"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Image {
                                width: 14; height: 14
                                source: "image://tinexus/display-brightness-symbolic"
                                sourceSize: Qt.size(14, 14)
                                opacity: 0.55
                            }

                            TinexusSlider {
                                id: brightnessSlider
                                width: 210
                                from: 10
                                to: 100
                                value: bridge.brightness
                                onMoved: (val) => bridge.setBrightness(Math.round(val))
                            }

                            Image {
                                width: 16; height: 16
                                source: "image://tinexus/display-brightness-symbolic"
                                sourceSize: Qt.size(16, 16)
                            }

                            Text {
                                width: 42
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(brightnessSlider.value) + "%"
                                color: root.pal.textSecondary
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

                TinexusSettingRow {
                    title: "Night Light"
                    subtitle: bridge.nightLight
                              ? ("Apply warm " + bridge.nightLightTemp + "K gamma curve to reduce eye strain")
                              : "Apply warm color curve to reduce eye strain"
                    showSeparator: true

                    TinexusSwitch {
                        checked: bridge.nightLight
                        onToggled: (val) => bridge.setNightLight(val)
                    }
                }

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
                                text: "Color Temperature"
                                color: bridge.nightLight ? root.pal.textPrimary : root.pal.textSecondary
                                font.pixelSize: 13
                            }

                            Text {
                                text: "2700K Warm  —  6500K Cool"
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            spacing: 8
                            Layout.alignment: Qt.AlignVCenter

                            Text {
                                text: "Warm"
                                color: "#f59e0b"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                                opacity: bridge.nightLight ? 0.9 : 0.45
                            }

                            TinexusSlider {
                                id: nightLightTempSlider
                                width: 170
                                from: 2700
                                to: 6500
                                stepSize: 100
                                enabled: bridge.nightLight
                                value: bridge.nightLightTemp
                                onPressedChanged: bridge.setNightLightDragging(pressed)
                                onMoved: (val) => bridge.previewNightLightTemp(Math.round(val))
                                onReleased: (val) => bridge.setNightLightTemp(Math.round(val))
                            }

                            Text {
                                text: "Cool"
                                color: "#38bdf8"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                                opacity: bridge.nightLight ? 0.9 : 0.45
                            }

                            Text {
                                width: 48
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(nightLightTempSlider._liveValue) + "K"
                                color: bridge.nightLight ? root.pal.textPrimary : root.pal.textSecondary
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

                TinexusSettingRow {
                    title: "Variable Refresh Rate (VRR)"
                    subtitle: bridge.vrrSupported ? "Adaptive sync supported by active display" : "Fixed refresh display (hardware VRR unsupported)"
                    showSeparator: false

                    TinexusSwitch {
                        checked: bridge.vrrEnabled
                        enabled: bridge.vrrSupported
                        onToggled: (val) => bridge.setVrrEnabled(val)
                    }
                }
            }
        }

        Text {
            text: "HARDWARE DETAILS"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: hwCol.implicitHeight

            ColumnLayout {
                id: hwCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Compositor Engine"
                    subtitle: typeof bridge !== "undefined" ? bridge.compositorInfo : "tinexus-comp (wlroots 0.19)"
                    showSeparator: false

                    Text {
                        text: "Active"
                        color: root.pal.success
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                }
            }
        }

        Item { height: 10 }
    }
}
