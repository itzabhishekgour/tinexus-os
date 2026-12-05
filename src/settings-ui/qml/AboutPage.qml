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

                // Header Banner inside card (Real Tinexus emblem + dynamic OS release + Device name)
                Item {
                    Layout.fillWidth: true
                    height: 76

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 18
                        spacing: 14

                        Rectangle {
                            width: 48
                            height: 48
                            radius: 13
                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.04)
                            border.color: root.pal.borderSubtle
                            border.width: 1

                            Image {
                                anchors.centerIn: parent
                                width: 32
                                height: 32
                                sourceSize.width: 64
                                sourceSize.height: 64
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                source: "image://tinexus/tinexus-logo"
                            }
                        }

                        ColumnLayout {
                            spacing: 2
                            Layout.fillWidth: true

                            Text {
                                text: "Tinexus OS"
                                color: root.pal.textPrimary
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }

                            Text {
                                text: typeof bridge !== "undefined"
                                      ? ("Version " + bridge.osReleaseVersion + "  •  " + bridge.deviceHostname)
                                      : "Version 1.0 (Aura)"
                                color: root.pal.textSecondary
                                font.pixelSize: 12
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        TinexusButton {
                            text: "System Report..."
                            onClicked: root.requestSystemReport()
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
                    title: "Storage"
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
                    id: rowLicense
                    title: "License"
                    showSeparator: false

                    Text {
                        width: rowLicense.controlItem.Layout.maximumWidth
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        text: "GPL-2.0-or-later / Apache-2.0"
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

                    Row {
                        spacing: 8

                        TinexusButton {
                            visible: typeof bridge !== "undefined" && bridge.updatesAvailable > 0
                            text: bridge.updateInstalling ? "Installing..." : ("Install (" + bridge.updatesAvailable + ")")
                            enabled: !bridge.updateChecking && !bridge.updateInstalling
                            onClicked: bridge.installUpdates()
                        }

                        TinexusButton {
                            text: bridge.updateChecking ? "Checking..." : "Check for Updates"
                            enabled: !bridge.updateChecking && !bridge.updateInstalling
                            onClicked: bridge.checkForUpdates()
                        }
                    }
                }
            }
        }

        Item { height: 10 }
    }
}
