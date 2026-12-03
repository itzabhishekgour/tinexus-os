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

    signal requestSystemReport()

    ColumnLayout {
        width: Math.min(parent.width - 48, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 4 }

        // Section Title: System Information
        Text {
            text: "SYSTEM INFORMATION"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card: About Tinexus Specs ─────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: aboutCol.implicitHeight

            ColumnLayout {
                id: aboutCol
                anchors.fill: parent
                spacing: 0

                // Header Banner inside card
                Item {
                    Layout.fillWidth: true
                    height: 64

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 14

                        TinexusSquircleIcon {
                            iconSize: 42
                            glyphSize: 22
                            iconColor: root.acc.primary
                            iconText: "T"
                        }

                        ColumnLayout {
                            spacing: 1
                            Layout.fillWidth: true

                            Text {
                                text: "Tinexus OS 1.0 (Aura)"
                                color: root.pal.textPrimary
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }

                            Text {
                                text: "Version 1.0 (Aura) • Build " + bridge.platformVersion
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            spacing: 8
                            TinexusButton {
                                text: "System Report..."
                                onClicked: root.requestSystemReport()
                            }
                            TinexusButton {
                                text: "Save Config"
                                primary: true
                                onClicked: bridge.saveConfig()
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

                // Specs Rows with hairline dividers
                TinexusSettingRow {
                    id: rowOs
                    title: "Operating System"
                    showSeparator: true

                    Text {
                        width: rowOs.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.osVersion : "Tinexus Linux (x86_64)"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowCpu
                    title: "Processor"
                    showSeparator: true

                    Text {
                        width: rowCpu.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.cpuModel : "Processor"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowMem
                    title: "Memory (RAM)"
                    showSeparator: true

                    Text {
                        width: rowMem.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.memInfo : "RAM"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowStorage
                    title: "System Storage"
                    showSeparator: true

                    Text {
                        width: rowStorage.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.storageInfo : "Storage"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowDisplay
                    title: "Display"
                    showSeparator: true

                    Text {
                        width: rowDisplay.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.displayInfo : "Display"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowComp
                    visible: false
                    Layout.preferredHeight: 0
                    title: "Wayland Compositor"
                    showSeparator: true

                    Text {
                        width: rowComp.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.compositorInfo : "tinexus-comp"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowGfx
                    title: "Graphics"
                    showSeparator: true

                    Text {
                        width: rowGfx.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: typeof bridge !== "undefined" ? bridge.graphicsEngine : "Graphics Engine"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowIpc
                    title: "IPC Architecture"
                    showSeparator: true

                    Text {
                        width: rowIpc.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: "D-Bus Architecture (sd-bus / io.tinexus.shell.*)"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }

                TinexusSettingRow {
                    id: rowLicense
                    title: "License"
                    showSeparator: false

                    Text {
                        width: rowLicense.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: "GPL-2.0 / Apache-2.0"
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                    }
                }
            }
        }

        // Section Title: Software Update
        Text {
            text: "SOFTWARE UPDATE"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── Grouped Card: Software Update ─────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: updateCol.implicitHeight

            ColumnLayout {
                id: updateCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Software Update"
                    subtitle: typeof bridge !== "undefined" ? bridge.updateStatus : ("Tinexus Platform v" + bridge.platformVersion)
                    showSeparator: false

                    TinexusButton {
                        text: bridge.updateChecking ? "Checking..." : "Check for Updates"
                        enabled: !bridge.updateChecking
                        onClicked: bridge.checkForUpdates()
                    }
                }
            }
        }

        Item { height: 10 }
    }
}
