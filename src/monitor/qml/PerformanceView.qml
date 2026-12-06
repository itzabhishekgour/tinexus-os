// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// PerformanceView.qml — Dedicated Detail Sub-Views (CPU, Memory, Disk, Network, Graphics)
// Uses native QSGGeometryNode SparklineGraph; draws only the active visible section
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import TinexusMonitor 1.0

Item {
    id: perfRoot
    required property var appWin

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

    function sampleSeriesAtX(series, widthPx, mouseX, unitSuffix) {
        if (!series || series.length === 0 || widthPx <= 0) return ""
        var step = widthPx / 59.0
        var idxFloat = (mouseX / step) - (60 - series.length)
        var idx = Math.max(0, Math.min(series.length - 1, Math.round(idxFloat)))
        var val = series[idx]
        var secsAgo = Math.round((series.length - 1 - idx) * 2.0)
        return val.toFixed(1) + unitSuffix + (secsAgo === 0 ? " (now)" : (" (-" + secsAgo + "s)"))
    }

    Flickable {
        id: perfScroll
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: perfInnerCol.implicitHeight + 32
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
            width: 5
        }

        ColumnLayout {
            id: perfInnerCol
            x: 20
            y: 16
            width: Math.max(240, perfScroll.width - 40)
            spacing: 14

            // ── 1. CPU DETAIL ─────────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: appWin.perfSection === "cpu"

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 200

                    RowLayout {
                        anchors.fill: parent
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: false
                            Layout.preferredWidth: 32
                            Layout.minimumWidth: 32
                            Layout.maximumWidth: 32
                            Layout.fillHeight: true
                            Layout.bottomMargin: 18

                            Text { text: "100%"; color: appWin.pal.textDisabled; font.pixelSize: 10; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
                            Item { Layout.fillHeight: true }
                            Text { text: "50%";  color: appWin.pal.textDisabled; font.pixelSize: 10; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
                            Item { Layout.fillHeight: true }
                            Text { text: "0%";   color: appWin.pal.textDisabled; font.pixelSize: 10; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 4

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                SparklineGraph {
                                    anchors.fill: parent
                                    visible: appWin.activeTab === 1 && appWin.perfSection === "cpu" && appWin.visible
                                    series: monitorBridge.cpuHistory
                                    maxValue: 100.0
                                    strokeColor: appWin.cpuSeriesColor
                                    fillTopColor: Qt.rgba(appWin.cpuSeriesColor.r, appWin.cpuSeriesColor.g, appWin.cpuSeriesColor.b, 0.28)
                                    fillBottomColor: Qt.rgba(appWin.cpuSeriesColor.r, appWin.cpuSeriesColor.g, appWin.cpuSeriesColor.b, 0.04)
                                    gridColor: appWin.chartGrid
                                    gridLines: 2
                                    lineWidth: 2.0
                                }

                                MouseArea {
                                    id: cpuHoverMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onPositionChanged: function(mouse) {
                                        cpuHoverTxt.text = perfRoot.sampleSeriesAtX(monitorBridge.cpuHistory, width, mouse.x, "%")
                                    }
                                }

                                Rectangle {
                                    visible: cpuHoverMa.containsMouse && cpuHoverTxt.text !== ""
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.margins: 6
                                    width: cpuHoverTxt.implicitWidth + 12
                                    height: 20
                                    radius: 5
                                    color: appWin.pal.bgCard
                                    border.color: appWin.pal.borderHairline
                                    border.width: 1
                                    Text {
                                        id: cpuHoverTxt
                                        anchors.centerIn: parent
                                        color: appWin.pal.textPrimary
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "60s ago"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                                Item { Layout.fillWidth: true }
                                Text { text: "now"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            }
                        }
                    }
                }

                // CPU Stats Strip (hides Speed or Uptime cleanly if unavailable)
                Flow {
                    Layout.fillWidth: true
                    spacing: 10

                    property int cardCount: 2 + (monitorBridge.cpuFreqStr !== "" ? 1 : 0) + (monitorBridge.uptimeStr !== "" ? 1 : 0)
                    property real statW: Math.max(120, Math.floor((width - spacing * (cardCount - 1)) / cardCount))

                    Rectangle {
                        width: parent.statW
                        height: 60
                        radius: 8
                        color: appWin.pal.bgCard
                        border.color: appWin.pal.borderHairline
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 2
                            Text { text: "Usage"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.cpuUsage.toFixed(0) + "%"; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }

                    Rectangle {
                        visible: monitorBridge.cpuFreqStr !== ""
                        width: parent.statW
                        height: 60
                        radius: 8
                        color: appWin.pal.bgCard
                        border.color: appWin.pal.borderHairline
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 2
                            Text { text: "Speed"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.cpuFreqStr; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                    }

                    Rectangle {
                        width: parent.statW
                        height: 60
                        radius: 8
                        color: appWin.pal.bgCard
                        border.color: appWin.pal.borderHairline
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 2
                            Text { text: "Processes"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: String(monitorBridge.totalProcessCount); color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }

                    Rectangle {
                        visible: monitorBridge.uptimeStr !== ""
                        width: parent.statW
                        height: 60
                        radius: 8
                        color: appWin.pal.bgCard
                        border.color: appWin.pal.borderHairline
                        border.width: 1

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 2
                            Text { text: "Uptime"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.uptimeStr; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                }

                // Per-Core Graphs Grid (wraps cleanly across widths)
                Flow {
                    id: coreGridFlow
                    Layout.fillWidth: true
                    spacing: 8

                    readonly property int cols: width >= 760 ? 4 : (width >= 520 ? 3 : 2)
                    readonly property real cellW: Math.floor((width - spacing * (cols - 1)) / cols)

                    Repeater {
                        model: monitorBridge.coreUsages

                        delegate: Rectangle {
                            width: coreGridFlow.cellW
                            height: 68
                            radius: 8
                            color: appWin.pal.bgCard
                            border.color: appWin.pal.borderHairline
                            border.width: 1

                            readonly property int coreIndex: index
                            readonly property var coreSeries: (coreIndex < monitorBridge.coreHistories.length) ? monitorBridge.coreHistories[coreIndex] : []

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 9
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Core " + (modelData.core + 1)
                                        color: appWin.pal.textSecondary
                                        font.pixelSize: 11
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: modelData.usage.toFixed(0) + "%"
                                        color: appWin.pal.textPrimary
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                }

                                SparklineGraph {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    visible: appWin.activeTab === 1 && appWin.perfSection === "cpu" && appWin.visible
                                    series: coreSeries
                                    maxValue: 100.0
                                    strokeColor: appWin.cpuSeriesColor
                                    fillTopColor: Qt.rgba(appWin.cpuSeriesColor.r, appWin.cpuSeriesColor.g, appWin.cpuSeriesColor.b, 0.25)
                                    fillBottomColor: Qt.rgba(appWin.cpuSeriesColor.r, appWin.cpuSeriesColor.g, appWin.cpuSeriesColor.b, 0.03)
                                    lineWidth: 1.5
                                }
                            }
                        }
                    }
                }
            }

            // ── 2. MEMORY DETAIL ──────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: appWin.perfSection === "memory"

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 210

                    RowLayout {
                        anchors.fill: parent
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: false
                            Layout.preferredWidth: 32
                            Layout.minimumWidth: 32
                            Layout.maximumWidth: 32
                            Layout.fillHeight: true
                            Layout.bottomMargin: 18

                            Text { text: "100%"; color: appWin.pal.textDisabled; font.pixelSize: 10; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
                            Item { Layout.fillHeight: true }
                            Text { text: "50%";  color: appWin.pal.textDisabled; font.pixelSize: 10; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
                            Item { Layout.fillHeight: true }
                            Text { text: "0%";   color: appWin.pal.textDisabled; font.pixelSize: 10; horizontalAlignment: Text.AlignRight; Layout.fillWidth: true }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 4

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                SparklineGraph {
                                    anchors.fill: parent
                                    visible: appWin.activeTab === 1 && appWin.perfSection === "memory" && appWin.visible
                                    series: monitorBridge.memHistory
                                    maxValue: 100.0
                                    strokeColor: appWin.memSeriesColor
                                    fillTopColor: Qt.rgba(appWin.memSeriesColor.r, appWin.memSeriesColor.g, appWin.memSeriesColor.b, 0.28)
                                    fillBottomColor: Qt.rgba(appWin.memSeriesColor.r, appWin.memSeriesColor.g, appWin.memSeriesColor.b, 0.04)
                                    gridColor: appWin.chartGrid
                                    gridLines: 2
                                    lineWidth: 2.0
                                }

                                MouseArea {
                                    id: memHoverMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onPositionChanged: function(mouse) {
                                        memHoverTxt.text = perfRoot.sampleSeriesAtX(monitorBridge.memHistory, width, mouse.x, "%")
                                    }
                                }

                                Rectangle {
                                    visible: memHoverMa.containsMouse && memHoverTxt.text !== ""
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    anchors.margins: 6
                                    width: memHoverTxt.implicitWidth + 12
                                    height: 20
                                    radius: 5
                                    color: appWin.pal.bgCard
                                    border.color: appWin.pal.borderHairline
                                    border.width: 1
                                    Text {
                                        id: memHoverTxt
                                        anchors.centerIn: parent
                                        color: appWin.pal.textPrimary
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text { text: "60s ago"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                                Item { Layout.fillWidth: true }
                                Text { text: "now"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            }
                        }
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 10
                    property int cardCount: 3 + (monitorBridge.memSwapTotalBytes > 0 ? 1 : 0)
                    property real statW: Math.max(120, Math.floor((width - spacing * (cardCount - 1)) / cardCount))

                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "In Use"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.memUsedGb; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Total RAM"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.memTotalGb; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Cached"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.memCachedGb; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        visible: monitorBridge.memSwapTotalBytes > 0
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Swap Used"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.memSwapUsedGb + " / " + monitorBridge.memSwapTotalGb; color: appWin.pal.textPrimary; font.pixelSize: 14; font.weight: Font.Bold; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    radius: 8
                    color: appWin.pal.bgCard
                    border.color: appWin.pal.borderHairline
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Memory Pressure"; color: appWin.pal.textSecondary; font.pixelSize: 12; Layout.fillWidth: true }
                            Text { text: monitorBridge.memUsagePct.toFixed(0) + "% allocated"; color: appWin.pal.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 7
                            radius: 3.5
                            color: appWin.trackBg
                            Rectangle {
                                width: Math.max(4, parent.width * Math.min(1.0, monitorBridge.memUsagePct / 100.0))
                                height: parent.height
                                radius: 3.5
                                color: appWin.memSeriesColor
                            }
                        }
                    }
                }
            }

            // ── 3. DISK DETAIL ────────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: appWin.perfSection === "disk"

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 210

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 4

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            SparklineGraph {
                                anchors.fill: parent
                                visible: appWin.activeTab === 1 && appWin.perfSection === "disk" && appWin.visible
                                series: monitorBridge.diskReadHistory
                                secondarySeries: monitorBridge.diskWriteHistory
                                maxValue: perfRoot.computePeak(monitorBridge.diskReadHistory, monitorBridge.diskWriteHistory, 128.0)
                                strokeColor: appWin.diskSeriesColor
                                secondaryColor: appWin.pal.warning
                                fillTopColor: Qt.rgba(appWin.diskSeriesColor.r, appWin.diskSeriesColor.g, appWin.diskSeriesColor.b, 0.28)
                                fillBottomColor: Qt.rgba(appWin.diskSeriesColor.r, appWin.diskSeriesColor.g, appWin.diskSeriesColor.b, 0.04)
                                gridColor: appWin.chartGrid
                                gridLines: 2
                                lineWidth: 2.0
                            }

                            MouseArea {
                                id: diskHoverMa
                                anchors.fill: parent
                                hoverEnabled: true
                                onPositionChanged: function(mouse) {
                                    diskHoverTxt.text = "R: " + perfRoot.sampleSeriesAtX(monitorBridge.diskReadHistory, width, mouse.x, " KB/s")
                                }
                            }

                            Rectangle {
                                visible: diskHoverMa.containsMouse && diskHoverTxt.text !== ""
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.margins: 6
                                width: diskHoverTxt.implicitWidth + 12
                                height: 20
                                radius: 5
                                color: appWin.pal.bgCard
                                border.color: appWin.pal.borderHairline
                                border.width: 1
                                Text {
                                    id: diskHoverTxt
                                    anchors.centerIn: parent
                                    color: appWin.pal.textPrimary
                                    font.pixelSize: 10
                                    font.weight: Font.Medium
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "60s ago"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "Read (green) · Write (amber)"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "now"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                        }
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 10
                    property int cardCount: 3 + (monitorBridge.rootTotalBytes > 0 ? 1 : 0)
                    property real statW: Math.max(120, Math.floor((width - spacing * (cardCount - 1)) / cardCount))

                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Read Speed"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.diskReadRate; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Write Speed"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.diskWriteRate; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "IOPS"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: String(monitorBridge.diskIops); color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        visible: monitorBridge.rootTotalBytes > 0
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Available (/)"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.rootAvailGb; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                }

                Rectangle {
                    visible: monitorBridge.rootTotalBytes > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    radius: 8
                    color: appWin.pal.bgCard
                    border.color: appWin.pal.borderHairline
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Root Filesystem (/)"; color: appWin.pal.textSecondary; font.pixelSize: 12; Layout.fillWidth: true }
                            Text { text: monitorBridge.rootUsedGb + " / " + monitorBridge.rootTotalGb + " (" + monitorBridge.rootUsagePct.toFixed(0) + "% full)"; color: appWin.pal.textPrimary; font.pixelSize: 12; font.weight: Font.DemiBold }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 7
                            radius: 3.5
                            color: appWin.trackBg
                            Rectangle {
                                width: Math.max(4, parent.width * Math.min(1.0, monitorBridge.rootUsagePct / 100.0))
                                height: parent.height
                                radius: 3.5
                                color: appWin.diskSeriesColor
                            }
                        }
                    }
                }
            }

            // ── 4. NETWORK DETAIL ─────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: appWin.perfSection === "network"

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 210

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 4

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            SparklineGraph {
                                anchors.fill: parent
                                visible: appWin.activeTab === 1 && appWin.perfSection === "network" && appWin.visible
                                series: monitorBridge.netRxHistory
                                secondarySeries: monitorBridge.netTxHistory
                                maxValue: perfRoot.computePeak(monitorBridge.netRxHistory, monitorBridge.netTxHistory, 128.0)
                                strokeColor: appWin.netSeriesColor
                                secondaryColor: appWin.pal.warning
                                fillTopColor: Qt.rgba(appWin.netSeriesColor.r, appWin.netSeriesColor.g, appWin.netSeriesColor.b, 0.28)
                                fillBottomColor: Qt.rgba(appWin.netSeriesColor.r, appWin.netSeriesColor.g, appWin.netSeriesColor.b, 0.04)
                                gridColor: appWin.chartGrid
                                gridLines: 2
                                lineWidth: 2.0
                            }

                            MouseArea {
                                id: netHoverMa
                                anchors.fill: parent
                                hoverEnabled: true
                                onPositionChanged: function(mouse) {
                                    netHoverTxt.text = "RX: " + perfRoot.sampleSeriesAtX(monitorBridge.netRxHistory, width, mouse.x, " KB/s")
                                }
                            }

                            Rectangle {
                                visible: netHoverMa.containsMouse && netHoverTxt.text !== ""
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.margins: 6
                                width: netHoverTxt.implicitWidth + 12
                                height: 20
                                radius: 5
                                color: appWin.pal.bgCard
                                border.color: appWin.pal.borderHairline
                                border.width: 1
                                Text {
                                    id: netHoverTxt
                                    anchors.centerIn: parent
                                    color: appWin.pal.textPrimary
                                    font.pixelSize: 10
                                    font.weight: Font.Medium
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "60s ago"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "Download RX (cyan) · Upload TX (amber)"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "now"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                        }
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 10
                    property int cardCount: 3 + (monitorBridge.netActiveInterface !== "" ? 1 : 0)
                    property real statW: Math.max(120, Math.floor((width - spacing * (cardCount - 1)) / cardCount))

                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Download (RX)"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.netRxRate; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Upload (TX)"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.netTxRate; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        visible: monitorBridge.netActiveInterface !== ""
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Interface"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text { text: monitorBridge.netActiveInterface; color: appWin.pal.textPrimary; font.pixelSize: 18; font.weight: Font.Bold }
                        }
                    }
                    Rectangle {
                        width: parent.statW; height: 60; radius: 8; color: appWin.pal.bgCard; border.color: appWin.pal.borderHairline; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 2
                            Text { text: "Link State"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                            Text {
                                text: monitorBridge.netConnected ? "Connected" : "Disconnected"
                                color: monitorBridge.netConnected ? appWin.pal.success : appWin.pal.textSecondary
                                font.pixelSize: 16
                                font.weight: Font.Bold
                            }
                        }
                    }
                }
            }

            // ── 5. GRAPHICS DETAIL (Adapter + Driver; no empty graph when unavailable) ──
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: appWin.perfSection === "graphics"

                Item {
                    visible: monitorBridge.gpuAvailable
                    Layout.fillWidth: true
                    Layout.preferredHeight: monitorBridge.gpuAvailable ? 200 : 0

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 4

                        SparklineGraph {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: appWin.activeTab === 1 && appWin.perfSection === "graphics" && appWin.visible && monitorBridge.gpuAvailable
                            series: monitorBridge.gpuHistory
                            maxValue: 100.0
                            strokeColor: appWin.gpuSeriesColor
                            fillTopColor: Qt.rgba(appWin.gpuSeriesColor.r, appWin.gpuSeriesColor.g, appWin.gpuSeriesColor.b, 0.28)
                            fillBottomColor: Qt.rgba(appWin.gpuSeriesColor.r, appWin.gpuSeriesColor.g, appWin.gpuSeriesColor.b, 0.04)
                            gridColor: appWin.chartGrid
                            gridLines: 2
                            lineWidth: 2.0
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "60s ago"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "now"; color: appWin.pal.textDisabled; font.pixelSize: 10 }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: gpuDetailsCol.implicitHeight + 28
                    radius: 10
                    color: appWin.pal.bgCard
                    border.color: appWin.pal.borderHairline
                    border.width: 1

                    ColumnLayout {
                        id: gpuDetailsCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 14
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            MonitorVectorIcon {
                                name: "gpu"
                                size: 20
                                color: appWin.gpuSeriesColor
                            }
                            Text {
                                text: monitorBridge.gpuDeviceName !== "" ? monitorBridge.gpuDeviceName : "Graphics Adapter"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 15
                                font.weight: Font.Bold
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: monitorBridge.gpuAvailable
                                text: monitorBridge.gpuAvailable ? (monitorBridge.gpuBusyPct.toFixed(0) + "%") : ""
                                color: appWin.gpuSeriesColor
                                font.pixelSize: 15
                                font.weight: Font.Bold
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: appWin.pal.borderSubtle
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 18
                            rowSpacing: 8

                            Text { visible: monitorBridge.gpuVendor !== ""; text: "Vendor"; color: appWin.pal.textSecondary; font.pixelSize: 12 }
                            Text { visible: monitorBridge.gpuVendor !== ""; text: monitorBridge.gpuVendor; color: appWin.pal.textPrimary; font.pixelSize: 12; font.weight: Font.Medium }

                            Text { visible: monitorBridge.gpuDriver !== ""; text: "Driver"; color: appWin.pal.textSecondary; font.pixelSize: 12 }
                            Text { visible: monitorBridge.gpuDriver !== ""; text: monitorBridge.gpuDriver; color: appWin.pal.textPrimary; font.pixelSize: 12; font.weight: Font.Medium }

                            Text { visible: monitorBridge.gpuTelemetryStatus !== ""; text: "Display Mode"; color: appWin.pal.textSecondary; font.pixelSize: 12 }
                            Text { visible: monitorBridge.gpuTelemetryStatus !== ""; text: monitorBridge.gpuTelemetryStatus; color: appWin.pal.textPrimary; font.pixelSize: 12; font.weight: Font.Medium; Layout.fillWidth: true; elide: Text.ElideRight }
                        }
                    }
                }
            }
        }
    }
}
