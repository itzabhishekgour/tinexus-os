// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    objectName: "aboutPage"
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property string relVer: (typeof bridge !== "undefined" && bridge.osReleaseVersion) ? bridge.osReleaseVersion : "1.0 (Aura)"
    readonly property string hostName: (typeof bridge !== "undefined" && bridge.deviceHostname) ? bridge.deviceHostname : "tinexus"
    readonly property string osStr: (typeof bridge !== "undefined" && bridge.osVersion) ? bridge.osVersion : "Tinexus Linux (x86_64)"
    readonly property string compStr: (typeof bridge !== "undefined" && bridge.compositorInfo && bridge.compositorInfo.length > 0) ? bridge.compositorInfo : "Tinexus Compositor (wlroots)"
    readonly property string cpuStr: (typeof bridge !== "undefined" && bridge.cpuModel) ? bridge.cpuModel : "Processor"
    readonly property string memStr: (typeof bridge !== "undefined" && bridge.memInfo) ? bridge.memInfo : "Memory"
    readonly property string storStr: (typeof bridge !== "undefined" && bridge.storageInfo) ? bridge.storageInfo : "Storage"
    readonly property string gfxStr: (typeof bridge !== "undefined" && bridge.graphicsEngine) ? bridge.graphicsEngine : "Graphics"
    readonly property string dispStr: (typeof bridge !== "undefined" && bridge.displayInfo) ? bridge.displayInfo : "Display"
    readonly property string updStatus: (typeof bridge !== "undefined" && bridge.updateStatus) ? bridge.updateStatus : "Ready to check for updates"
    readonly property bool updChecking: (typeof bridge !== "undefined") ? bridge.updateChecking : false
    readonly property bool updInstalling: (typeof bridge !== "undefined") ? bridge.updateInstalling : false
    readonly property int updCount: (typeof bridge !== "undefined") ? bridge.updatesAvailable : 0

    signal requestSystemReport()

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── OS & Device Identity Card ──────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: heroRow.implicitHeight + 28

            RowLayout {
                id: heroRow
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                anchors.topMargin: 14
                anchors.bottomMargin: 14
                spacing: 16

                Rectangle {
                    width: 52
                    height: 52
                    radius: 14
                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.035)
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Image {
                        anchors.centerIn: parent
                        width: 34
                        height: 34
                        sourceSize: Qt.size(68, 68)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        source: "image://tinexus/tinexus-logo"
                    }
                }

                ColumnLayout {
                    spacing: 3
                    Layout.fillWidth: true
                    Layout.minimumWidth: 140

                    Text {
                        text: "Tinexus OS"
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(17)
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: "Version " + root.relVer
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Rectangle {
                    height: 24
                    width: hostBadgeText.implicitWidth + 16
                    radius: 12
                    color: root.pal.bgSidebar
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Text {
                        id: hostBadgeText
                        anchors.centerIn: parent
                        text: root.hostName
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(11)
                        font.weight: Font.Medium
                    }
                }
            }
        }

        // ── Section 1: About ───────────────────────────────────────────────
        Text {
            text: "About"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: aboutCol.implicitHeight

            ColumnLayout {
                id: aboutCol
                anchors.fill: parent
                spacing: 0

                Repeater {
                    model: [
                        { label: "Device Name",      value: root.hostName },
                        { label: "Operating System", value: root.osStr },
                        { label: "Compositor",       value: root.compStr },
                        { label: "License",          value: "GPL-2.0-or-later / Apache-2.0" }
                    ]

                    delegate: Item {
                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        height: Math.round(42 * Math.max(1.0, Theme.fontScale))

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 16

                            Text {
                                text: modelData.label
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                            }

                            Text {
                                text: modelData.value
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(12)
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                Layout.minimumWidth: 120
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: root.pal.borderSubtle
                            visible: index < 3
                        }
                    }
                }
            }
        }

        // ── Section 2: Hardware ────────────────────────────────────────────
        Text {
            text: "Hardware"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: hwCol.implicitHeight

            ColumnLayout {
                id: hwCol
                anchors.fill: parent
                spacing: 0

                Repeater {
                    model: [
                        { label: "Processor", value: root.cpuStr },
                        { label: "Memory",    value: root.memStr },
                        { label: "Storage",   value: root.storStr },
                        { label: "Graphics",  value: root.gfxStr },
                        { label: "Display",   value: root.dispStr }
                    ]

                    delegate: Item {
                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        height: Math.round(42 * Math.max(1.0, Theme.fontScale))

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 16

                            Text {
                                text: modelData.label
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                            }

                            Text {
                                text: modelData.value
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(12)
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                Layout.minimumWidth: 120
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: root.pal.borderSubtle
                            visible: index < 4
                        }
                    }
                }
            }
        }

        // ── Section 3: Updates & Diagnostics ───────────────────────────────
        Text {
            text: "Updates & Diagnostics"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: maintCol.implicitHeight

            ColumnLayout {
                id: maintCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Software Update"
                    subtitle: root.updStatus
                    showSeparator: true

                    RowLayout {
                        spacing: 8

                        TinexusButton {
                            visible: root.updCount > 0
                            text: root.updInstalling ? "Installing..." : ("Install (" + root.updCount + ")")
                            iconName: "system-software-install-symbolic"
                            primary: true
                            enabled: !root.updChecking && !root.updInstalling
                            onClicked: if (typeof bridge !== "undefined") bridge.installUpdates()
                        }

                        TinexusButton {
                            text: root.updChecking ? "Checking..." : "Check for Updates"
                            iconName: "system-software-update-symbolic"
                            enabled: !root.updChecking && !root.updInstalling
                            onClicked: if (typeof bridge !== "undefined") bridge.checkForUpdates()
                        }
                    }
                }

                TinexusSettingRow {
                    title: "System Diagnostics"
                    subtitle: "Inspect hardware details and running platform services"
                    showSeparator: false

                    TinexusButton {
                        text: "System Report..."
                        iconName: "dialog-information-symbolic"
                        onClicked: root.requestSystemReport()
                    }
                }
            }
        }

        Item { height: 14 }
    }
}
