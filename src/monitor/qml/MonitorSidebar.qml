// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorSidebar.qml — Processes, Services & Live PERFORMANCE Sparkline Group
// Uses SceneGraph SparklineGraph (zero Canvas bitmap overhead); scrolls cleanly
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import TinexusMonitor 1.0

Rectangle {
    id: sidebarRoot
    required property var appWin

    readonly property bool compactMode: appWin.width < 840
    Layout.preferredWidth: compactMode ? 116 : 228
    Layout.fillHeight: true
    color: appWin.pal.bgSidebar

    function computePeak(a, b, minPeak) {
        var peak = minPeak
        if (a) {
            for (var i = 0; i < a.length; ++i) {
                if (a[i] > peak) peak = a[i]
            }
        }
        if (b) {
            for (var j = 0; j < b.length; ++j) {
                if (b[j] > peak) peak = b[j]
            }
        }
        return peak * 1.15
    }

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: appWin.pal.borderHairline
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Draggable App Identity Header
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 46

            MouseArea {
                anchors.fill: parent
                onPressed: appWin.startSystemMove()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: sidebarRoot.compactMode ? 12 : 16
                anchors.rightMargin: sidebarRoot.compactMode ? 12 : 12
                spacing: 8

                MonitorVectorIcon {
                    name: "activity"
                    size: 16
                    color: appWin.accentColor
                    Layout.alignment: Qt.AlignVCenter | (sidebarRoot.compactMode ? Qt.AlignHCenter : Qt.AlignLeft)
                }

                Text {
                    visible: !sidebarRoot.compactMode
                    text: "Activity Monitor"
                    color: appWin.pal.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                }

                Item {
                    visible: sidebarRoot.compactMode
                    Layout.fillWidth: true
                }
            }
        }

        Flickable {
            id: sidebarScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: sideCol.implicitHeight + 16
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                width: 4
            }

            ColumnLayout {
                id: sideCol
                width: sidebarScroll.width - 20
                x: 10
                y: 4
                spacing: 4

                // Primary View Selectors: Processes & Services
                Repeater {
                    model: [
                        { label: "Processes", icon: "processes", tab: 0 },
                        { label: "Services",  icon: "services",  tab: 2 }
                    ]

                    delegate: Rectangle {
                        id: navBtn
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        radius: 8
                        readonly property bool isSelected: appWin.activeTab === modelData.tab
                        color: navBtn.isSelected
                               ? appWin.accentColor
                               : (navMa.pressed ? appWin.pal.pressedFill : (navMa.containsMouse ? appWin.pal.hoverFill : "transparent"))

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 9

                            MonitorVectorIcon {
                                name: modelData.icon
                                size: 15
                                color: navBtn.isSelected ? appWin.accentBtnText : appWin.pal.textSecondary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                visible: !sidebarRoot.compactMode
                                text: modelData.label
                                color: navBtn.isSelected ? appWin.accentBtnText : appWin.pal.textPrimary
                                font.pixelSize: 13
                                font.weight: navBtn.isSelected ? Font.DemiBold : Font.Normal
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: sidebarRoot.compactMode
                                text: modelData.tab === 0 ? monitorBridge.processCount : monitorBridge.services.length
                                color: navBtn.isSelected ? appWin.accentBtnText : appWin.pal.textSecondary
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        ToolTip.visible: navMa.containsMouse && sidebarRoot.compactMode
                        ToolTip.delay: 400
                        ToolTip.text: modelData.label

                        MouseArea {
                            id: navMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: appWin.selectTab(modelData.tab)
                        }
                    }
                }

                Item { Layout.preferredHeight: 8 }

                Text {
                    visible: !sidebarRoot.compactMode
                    text: "PERFORMANCE"
                    color: appWin.pal.textSecondary
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.6
                    Layout.leftMargin: 8
                    Layout.bottomMargin: 2
                }

                // CPU Sidebar Item
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: sidebarRoot.compactMode ? 36 : (cpuSubTxt.visible ? 68 : 54)
                    radius: 9
                    readonly property bool selected: appWin.activeTab === 1 && appWin.perfSection === "cpu"
                    color: selected ? appWin.acc.selected_tint : (cpuItemMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                    border.color: selected ? appWin.accentColor : "transparent"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 7
                        anchors.bottomMargin: 7
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            MonitorVectorIcon {
                                name: "cpu"
                                size: 15
                                color: appWin.cpuSeriesColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Text {
                                visible: !sidebarRoot.compactMode
                                text: "CPU"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Text {
                                text: monitorBridge.cpuUsage.toFixed(0) + "%"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.Bold
                                Layout.fillWidth: sidebarRoot.compactMode
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        SparklineGraph {
                            visible: !sidebarRoot.compactMode
                            Layout.fillWidth: true
                            Layout.preferredHeight: 20
                            series: monitorBridge.cpuHistory
                            maxValue: 100.0
                            strokeColor: appWin.cpuSeriesColor
                            fillTopColor: Qt.rgba(appWin.cpuSeriesColor.r, appWin.cpuSeriesColor.g, appWin.cpuSeriesColor.b, 0.25)
                            fillBottomColor: Qt.rgba(appWin.cpuSeriesColor.r, appWin.cpuSeriesColor.g, appWin.cpuSeriesColor.b, 0.02)
                            lineWidth: 1.4
                        }

                        Text {
                            id: cpuSubTxt
                            visible: !sidebarRoot.compactMode && text !== ""
                            text: monitorBridge.cpuCoresCount + " threads" + (monitorBridge.cpuFreqStr !== "" ? (" · " + monitorBridge.cpuFreqStr) : "")
                            color: appWin.pal.textSecondary
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    ToolTip.visible: cpuItemMa.containsMouse && sidebarRoot.compactMode
                    ToolTip.delay: 400
                    ToolTip.text: "CPU · " + monitorBridge.cpuUsage.toFixed(0) + "%"

                    MouseArea {
                        id: cpuItemMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.selectPerf("cpu")
                    }
                }

                // Memory Sidebar Item
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: sidebarRoot.compactMode ? 36 : 68
                    radius: 9
                    readonly property bool selected: appWin.activeTab === 1 && appWin.perfSection === "memory"
                    color: selected ? appWin.acc.selected_tint : (memItemMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                    border.color: selected ? appWin.accentColor : "transparent"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 7
                        anchors.bottomMargin: 7
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            MonitorVectorIcon {
                                name: "memory"
                                size: 15
                                color: appWin.memSeriesColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Text {
                                visible: !sidebarRoot.compactMode
                                text: "Memory"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Text {
                                text: monitorBridge.memUsagePct.toFixed(0) + "%"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.Bold
                                Layout.fillWidth: sidebarRoot.compactMode
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        SparklineGraph {
                            visible: !sidebarRoot.compactMode
                            Layout.fillWidth: true
                            Layout.preferredHeight: 20
                            series: monitorBridge.memHistory
                            maxValue: 100.0
                            strokeColor: appWin.memSeriesColor
                            fillTopColor: Qt.rgba(appWin.memSeriesColor.r, appWin.memSeriesColor.g, appWin.memSeriesColor.b, 0.24)
                            fillBottomColor: Qt.rgba(appWin.memSeriesColor.r, appWin.memSeriesColor.g, appWin.memSeriesColor.b, 0.02)
                            lineWidth: 1.4
                        }

                        Text {
                            visible: !sidebarRoot.compactMode
                            text: (monitorBridge.memUsedBytes / 1073741824.0).toFixed(1) + " of " + (monitorBridge.memTotalBytes / 1073741824.0).toFixed(1) + " GB"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    ToolTip.visible: memItemMa.containsMouse && sidebarRoot.compactMode
                    ToolTip.delay: 400
                    ToolTip.text: "Memory · " + monitorBridge.memUsagePct.toFixed(0) + "%"

                    MouseArea {
                        id: memItemMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.selectPerf("memory")
                    }
                }

                // Disk Sidebar Item
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: sidebarRoot.compactMode ? 36 : (diskSubTxt.visible ? 68 : 54)
                    radius: 9
                    readonly property bool selected: appWin.activeTab === 1 && appWin.perfSection === "disk"
                    color: selected ? appWin.acc.selected_tint : (diskItemMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                    border.color: selected ? appWin.accentColor : "transparent"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 7
                        anchors.bottomMargin: 7
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            MonitorVectorIcon {
                                name: "disk-io"
                                size: 15
                                color: appWin.diskSeriesColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Text {
                                visible: !sidebarRoot.compactMode
                                text: "Disk"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Text {
                                text: monitorBridge.diskTotalRate
                                color: appWin.pal.textPrimary
                                font.pixelSize: sidebarRoot.compactMode ? 10 : 11
                                font.weight: Font.Bold
                                Layout.fillWidth: sidebarRoot.compactMode
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                        }

                        SparklineGraph {
                            visible: !sidebarRoot.compactMode
                            Layout.fillWidth: true
                            Layout.preferredHeight: 20
                            series: monitorBridge.diskReadHistory
                            secondarySeries: monitorBridge.diskWriteHistory
                            maxValue: sidebarRoot.computePeak(monitorBridge.diskReadHistory, monitorBridge.diskWriteHistory, 64.0)
                            strokeColor: appWin.diskSeriesColor
                            secondaryColor: Qt.rgba(appWin.diskSeriesColor.r, appWin.diskSeriesColor.g, appWin.diskSeriesColor.b, 0.5)
                            fillTopColor: Qt.rgba(appWin.diskSeriesColor.r, appWin.diskSeriesColor.g, appWin.diskSeriesColor.b, 0.24)
                            fillBottomColor: Qt.rgba(appWin.diskSeriesColor.r, appWin.diskSeriesColor.g, appWin.diskSeriesColor.b, 0.02)
                            lineWidth: 1.4
                        }

                        Text {
                            id: diskSubTxt
                            visible: !sidebarRoot.compactMode && monitorBridge.rootTotalBytes > 0
                            text: "/ · " + monitorBridge.rootUsagePct.toFixed(0) + "% full"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    ToolTip.visible: diskItemMa.containsMouse && sidebarRoot.compactMode
                    ToolTip.delay: 400
                    ToolTip.text: "Disk · " + monitorBridge.diskTotalRate

                    MouseArea {
                        id: diskItemMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.selectPerf("disk")
                    }
                }

                // Network Sidebar Item
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: sidebarRoot.compactMode ? 36 : 68
                    radius: 9
                    readonly property bool selected: appWin.activeTab === 1 && appWin.perfSection === "network"
                    color: selected ? appWin.acc.selected_tint : (netItemMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                    border.color: selected ? appWin.accentColor : "transparent"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 7
                        anchors.bottomMargin: 7
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            MonitorVectorIcon {
                                name: "network"
                                size: 15
                                color: appWin.netSeriesColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Text {
                                visible: !sidebarRoot.compactMode
                                text: "Network"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Text {
                                text: monitorBridge.netTotalRate
                                color: appWin.pal.textPrimary
                                font.pixelSize: sidebarRoot.compactMode ? 10 : 11
                                font.weight: Font.Bold
                                Layout.fillWidth: sidebarRoot.compactMode
                                horizontalAlignment: Text.AlignRight
                                elide: Text.ElideRight
                            }
                        }

                        SparklineGraph {
                            visible: !sidebarRoot.compactMode
                            Layout.fillWidth: true
                            Layout.preferredHeight: 20
                            series: monitorBridge.netRxHistory
                            secondarySeries: monitorBridge.netTxHistory
                            maxValue: sidebarRoot.computePeak(monitorBridge.netRxHistory, monitorBridge.netTxHistory, 64.0)
                            strokeColor: appWin.netSeriesColor
                            secondaryColor: Qt.rgba(appWin.netSeriesColor.r, appWin.netSeriesColor.g, appWin.netSeriesColor.b, 0.5)
                            fillTopColor: Qt.rgba(appWin.netSeriesColor.r, appWin.netSeriesColor.g, appWin.netSeriesColor.b, 0.24)
                            fillBottomColor: Qt.rgba(appWin.netSeriesColor.r, appWin.netSeriesColor.g, appWin.netSeriesColor.b, 0.02)
                            lineWidth: 1.4
                        }

                        Text {
                            visible: !sidebarRoot.compactMode
                            text: monitorBridge.netConnected ? (monitorBridge.netActiveInterface + " · connected") : "Disconnected"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    ToolTip.visible: netItemMa.containsMouse && sidebarRoot.compactMode
                    ToolTip.delay: 400
                    ToolTip.text: "Network · " + monitorBridge.netTotalRate

                    MouseArea {
                        id: netItemMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.selectPerf("network")
                    }
                }

                // Graphics Sidebar Item (no empty graph when hardware busy % is unavailable)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: sidebarRoot.compactMode ? 36 : (monitorBridge.gpuAvailable ? 68 : 44)
                    radius: 9
                    readonly property bool selected: appWin.activeTab === 1 && appWin.perfSection === "graphics"
                    color: selected ? appWin.acc.selected_tint : (gpuItemMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                    border.color: selected ? appWin.accentColor : "transparent"
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        anchors.topMargin: 7
                        anchors.bottomMargin: 7
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            MonitorVectorIcon {
                                name: "gpu"
                                size: 15
                                color: appWin.gpuSeriesColor
                                Layout.alignment: Qt.AlignVCenter
                            }
                            Text {
                                visible: !sidebarRoot.compactMode
                                text: "Graphics"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Text {
                                visible: monitorBridge.gpuAvailable
                                text: monitorBridge.gpuAvailable ? (monitorBridge.gpuBusyPct.toFixed(0) + "%") : ""
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.Bold
                                Layout.fillWidth: sidebarRoot.compactMode
                                horizontalAlignment: Text.AlignRight
                            }
                        }

                        SparklineGraph {
                            visible: !sidebarRoot.compactMode && monitorBridge.gpuAvailable
                            Layout.fillWidth: true
                            Layout.preferredHeight: 20
                            series: monitorBridge.gpuHistory
                            maxValue: 100.0
                            strokeColor: appWin.gpuSeriesColor
                            fillTopColor: Qt.rgba(appWin.gpuSeriesColor.r, appWin.gpuSeriesColor.g, appWin.gpuSeriesColor.b, 0.24)
                            fillBottomColor: Qt.rgba(appWin.gpuSeriesColor.r, appWin.gpuSeriesColor.g, appWin.gpuSeriesColor.b, 0.02)
                            lineWidth: 1.4
                        }

                        Text {
                            visible: !sidebarRoot.compactMode && text !== ""
                            text: monitorBridge.gpuDriver !== "" ? monitorBridge.gpuDriver : monitorBridge.gpuVendor
                            color: appWin.pal.textSecondary
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    ToolTip.visible: gpuItemMa.containsMouse && sidebarRoot.compactMode
                    ToolTip.delay: 400
                    ToolTip.text: "Graphics" + (monitorBridge.gpuDriver !== "" ? (" · " + monitorBridge.gpuDriver) : "")

                    MouseArea {
                        id: gpuItemMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.selectPerf("graphics")
                    }
                }
            }
        }
    }
}
