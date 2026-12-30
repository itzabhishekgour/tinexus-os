// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "aboutPage"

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

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() { pageStack.popSubPage() }
    function resetSubPage() { pageStack.resetToRoot() }
    function openSubPage(name) {
        if (name === "system") pageStack.pushSubPage(systemSubPage)
        else if (name === "hardware") pageStack.pushSubPage(hardwareSubPage)
    }

    signal requestSystemReport()

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: aboutRootPage
    }

    // ── Root Overview Page ─────────────────────────────────────────────────
    Component {
        id: aboutRootPage

        ScrollView {
            id: aboutRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

            ColumnLayout {
                width: Math.max(300, Math.min(aboutRootScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                // OS & Device Identity Card
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: heroRow.implicitHeight + 32

                    RowLayout {
                        id: heroRow
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 18
                        anchors.topMargin: 16
                        anchors.bottomMargin: 16
                        spacing: 16

                        Rectangle {
                            width: 56
                            height: 56
                            radius: 15
                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.035)
                            border.color: root.pal.borderHairline
                            border.width: 1

                            Image {
                                anchors.centerIn: parent
                                width: 36
                                height: 36
                                sourceSize: Qt.size(72, 72)
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                source: "image://tinexus/tinexus-logo"
                            }
                        }

                        ColumnLayout {
                            spacing: 4
                            Layout.fillWidth: true
                            Layout.minimumWidth: 140

                            Text {
                                text: qsTr("Tinexus OS")
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(18)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: qsTr("Version %1").arg(root.relVer)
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

                // System & Hardware Drill-Down Rows
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: overviewCol.implicitHeight

                    ColumnLayout {
                        id: overviewCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("About This Computer")
                            subtitle: qsTr("Operating system, kernel, compositor, and license")
                            iconName: "dialog-information-symbolic"
                            iconColor: root.acc.primary
                            valueText: root.hostName
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(systemSubPage)
                        }

                        TinexusNavRow {
                            title: qsTr("Hardware")
                            subtitle: qsTr("Processor, memory, storage, graphics, and display")
                            iconName: "computer-symbolic"
                            iconColor: "#30D158"
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(hardwareSubPage)
                        }
                    }
                }

                // Updates & Diagnostics
                Text {
                    text: qsTr("Updates & Diagnostics")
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
                            title: qsTr("Software Update")
                            subtitle: root.updStatus
                            showSeparator: true

                            RowLayout {
                                spacing: 8

                                TinexusButton {
                                    visible: root.updCount > 0
                                    text: root.updInstalling ? qsTr("Installing...") : qsTr("Install (%1)").arg(root.updCount)
                                    iconName: "system-software-install-symbolic"
                                    primary: true
                                    enabled: !root.updChecking && !root.updInstalling
                                    onClicked: if (typeof bridge !== "undefined") bridge.installUpdates()
                                }

                                TinexusButton {
                                    text: root.updChecking ? qsTr("Checking...") : qsTr("Check for Updates")
                                    iconName: "system-software-update-symbolic"
                                    enabled: !root.updChecking && !root.updInstalling
                                    onClicked: if (typeof bridge !== "undefined") bridge.checkForUpdates()
                                }
                            }
                        }

                        TinexusNavRow {
                            title: qsTr("System Report")
                            subtitle: qsTr("Inspect hardware details and running platform services")
                            iconName: "utilities-system-monitor-symbolic"
                            iconColor: root.pal.textSecondary
                            showSeparator: false
                            onClicked: root.requestSystemReport()
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 1: About This Computer ─────────────────────────────────────
    Component {
        id: systemSubPage

        ScrollView {
            id: sysDetailScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("About This Computer")

            ColumnLayout {
                width: Math.max(300, Math.min(sysDetailScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10

                Item { height: 2 }

                Text {
                    text: qsTr("Software & Identity")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: aboutDetailCol.implicitHeight

                    ColumnLayout {
                        id: aboutDetailCol
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: [
                                { label: qsTr("Device Name"),      value: root.hostName },
                                { label: qsTr("Version"),          value: root.relVer },
                                { label: qsTr("Operating System"), value: root.osStr },
                                { label: qsTr("Compositor"),       value: root.compStr },
                                { label: qsTr("License"),          value: "GPL-2.0-or-later / Apache-2.0" }
                            ]

                            delegate: Item {
                                required property var modelData
                                required property int index

                                Layout.fillWidth: true
                                implicitHeight: Math.max(Math.round(44 * Math.max(1.0, Theme.fontScale)), valCol.implicitHeight + 18)
                                height: implicitHeight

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
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ColumnLayout {
                                        id: valCol
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        Layout.alignment: Qt.AlignVCenter

                                        Text {
                                            text: modelData.value
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(12)
                                            horizontalAlignment: Text.AlignRight
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            Layout.fillWidth: true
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
                                    visible: index < 4
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 2: Hardware Specifications ─────────────────────────────────
    Component {
        id: hardwareSubPage

        ScrollView {
            id: hwDetailScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Hardware")

            ColumnLayout {
                width: Math.max(300, Math.min(hwDetailScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10

                Item { height: 2 }

                Text {
                    text: qsTr("Hardware Details")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: hwDetailCol.implicitHeight

                    ColumnLayout {
                        id: hwDetailCol
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: [
                                { label: qsTr("Processor"), value: root.cpuStr },
                                { label: qsTr("Memory"),    value: root.memStr },
                                { label: qsTr("Storage"),   value: root.storStr },
                                { label: qsTr("Graphics"),  value: root.gfxStr },
                                { label: qsTr("Display"),   value: root.dispStr }
                            ]

                            delegate: Item {
                                required property var modelData
                                required property int index

                                Layout.fillWidth: true
                                implicitHeight: Math.max(Math.round(44 * Math.max(1.0, Theme.fontScale)), hwValCol.implicitHeight + 18)
                                height: implicitHeight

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
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ColumnLayout {
                                        id: hwValCol
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        Layout.alignment: Qt.AlignVCenter

                                        Text {
                                            text: modelData.value
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(12)
                                            horizontalAlignment: Text.AlignRight
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            Layout.fillWidth: true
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
                                    visible: index < 4
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }
}
