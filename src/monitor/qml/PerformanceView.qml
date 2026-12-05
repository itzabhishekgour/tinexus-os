// ============================================================================
// PerformanceView.qml — Live CPU, RAM, GPU, Separate Disk & Network Charts
// ============================================================================
import QtQuick
import QtQuick.Layouts

Item {
    id: perfRoot
    required property var appWin

    function repaintAllCharts() {
        cpuCanvas.requestPaint()
        memCanvas.requestPaint()
        gpuCanvas.requestPaint()
        diskCanvas.requestPaint()
        netCanvas.requestPaint()
    }

    function drawSparkline(ctx, w, h, series, maxVal, strokeColor, fillTop, fillBot, drawGrid) {
        if (drawGrid) {
            ctx.strokeStyle = appWin.chartGrid
            ctx.lineWidth = 1
            for (var g = 1; g <= 3; ++g) {
                var gy = Math.round((h / 4.0) * g) + 0.5
                ctx.beginPath()
                ctx.moveTo(0, gy)
                ctx.lineTo(w, gy)
                ctx.stroke()
            }
        }
        if (!series || series.length < 2 || maxVal <= 0) return

        var step = w / 59.0
        ctx.beginPath()
        ctx.moveTo((60 - series.length) * step, h)
        for (var i = 0; i < series.length; ++i) {
            var val = Math.min(maxVal, Math.max(0.0, series[i]))
            var x = (60 - series.length + i) * step
            var y = h - (val / maxVal) * (h - 4) - 2
            ctx.lineTo(x, y)
        }
        ctx.lineTo(w, h)
        ctx.closePath()

        var grad = ctx.createLinearGradient(0, 0, 0, h)
        grad.addColorStop(0, fillTop)
        grad.addColorStop(1, fillBot)
        ctx.fillStyle = grad
        ctx.fill()

        ctx.beginPath()
        for (var j = 0; j < series.length; ++j) {
            var v = Math.min(maxVal, Math.max(0.0, series[j]))
            var px = (60 - series.length + j) * step
            var py = h - (v / maxVal) * (h - 4) - 2
            if (j === 0) ctx.moveTo(px, py)
            else ctx.lineTo(px, py)
        }
        ctx.strokeStyle = strokeColor
        ctx.lineWidth = 2
        ctx.stroke()
    }

    function sampleSeriesAtX(series, widthPx, mouseX, unitSuffix) {
        if (!series || series.length === 0 || widthPx <= 0) return ""
        var step = widthPx / 59.0
        var idxFloat = (mouseX / step) - (60 - series.length)
        var idx = Math.max(0, Math.min(series.length - 1, Math.round(idxFloat)))
        var val = series[idx]
        var secsAgo = Math.round((series.length - 1 - idx) * 1.5)
        return val.toFixed(1) + unitSuffix + (secsAgo === 0 ? " (now)" : (" (-" + secsAgo + "s)"))
    }

    Connections {
        target: monitorBridge
        function onHistoryChanged() {
            if (appWin.activeTab === 1 && appWin.visible) {
                perfRoot.repaintAllCharts()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        // Top Hardware Telemetry Strip (responsive, elided)
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            radius: 9
            color: appWin.pal.bgCard
            border.color: appWin.pal.borderHairline
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 14

                Text {
                    text: "TEMP " + monitorBridge.cpuTemperatureStr
                    color: appWin.accentColor
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Text {
                    text: "GPU " + (monitorBridge.gpuAvailable ? (monitorBridge.gpuBusyPct.toFixed(0) + "%") : monitorBridge.gpuDriver)
                    color: appWin.pal.success
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: monitorBridge.hasBattery
                          ? ("PWR " + monitorBridge.batteryPercent + "% (" + monitorBridge.powerStatus + (monitorBridge.powerWatts > 0 ? (", " + monitorBridge.powerWatts.toFixed(1) + "W") : "") + ")")
                          : "PWR AC Supply"
                    color: appWin.pal.warning
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Text {
                    text: "NIC " + monitorBridge.netActiveInterface + " · " + monitorBridge.diskIops + " IOPS"
                    color: appWin.pal.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: 2
            rowSpacing: 10
            columnSpacing: 10

            // ── 1. CPU & Per-Core Card ─────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: appWin.pal.bgCard
                border.color: appWin.pal.borderHairline
                border.width: 1
                clip: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        MonitorVectorIcon { name: "cpu"; size: 15; color: appWin.accentColor }
                        Text {
                            text: "Processor (CPU)"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Text {
                            text: monitorBridge.cpuUsage.toFixed(1) + "%"
                            color: appWin.accentColor
                            font.pixelSize: 13
                            font.weight: Font.Bold
                        }
                    }

                    Text {
                        text: monitorBridge.cpuModel + " (" + monitorBridge.cpuCoresCount + " Cores)"
                        color: appWin.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Canvas {
                        id: cpuCanvas
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.reset()
                            ctx.fillStyle = appWin.chartBg
                            ctx.fillRect(0, 0, width, height)
                            var c = appWin.accentColor
                            perfRoot.drawSparkline(ctx, width, height, monitorBridge.cpuHistory, 100.0,
                                                   c.toString(), Qt.rgba(c.r, c.g, c.b, 0.30).toString(), Qt.rgba(c.r, c.g, c.b, 0.02).toString(), true)
                        }

                        MouseArea {
                            id: cpuHoverMa
                            anchors.fill: parent
                            hoverEnabled: true
                        }
                        Rectangle {
                            visible: cpuHoverMa.containsMouse && monitorBridge.cpuHistory.length > 0
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 6
                            width: cpuHoverTxt.implicitWidth + 12
                            height: 20
                            radius: 4
                            color: appWin.pal.bgCard
                            border.color: appWin.pal.borderHairline
                            border.width: 1
                            Text {
                                id: cpuHoverTxt
                                anchors.centerIn: parent
                                text: perfRoot.sampleSeriesAtX(monitorBridge.cpuHistory, cpuCanvas.width, cpuHoverMa.mouseX, "%")
                                color: appWin.pal.textPrimary
                                font.pixelSize: 10
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 12
                        spacing: 3
                        Repeater {
                            model: monitorBridge.coreUsages
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 5
                                radius: 2.5
                                color: appWin.pal.inputBg
                                Rectangle {
                                    width: parent.width * Math.min(1.0, Math.max(0.0, modelData.usage / 100.0))
                                    height: parent.height
                                    radius: 2.5
                                    color: modelData.usage > 80 ? appWin.pal.error : appWin.accentColor
                                }
                            }
                        }
                    }
                }
            }

            // ── 2. Physical Memory & Swap Card ─────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: appWin.pal.bgCard
                border.color: appWin.pal.borderHairline
                border.width: 1
                clip: true

                ColumnLayout {
                    id: memCardCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        MonitorVectorIcon { name: "memory"; size: 15; color: appWin.accentColor }
                        Text {
                            text: "Memory (RAM)"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Text {
                            text: monitorBridge.memUsedGb + " / " + monitorBridge.memTotalGb + " (" + monitorBridge.memUsagePct.toFixed(0) + "%)"
                            color: appWin.accentColor
                            font.pixelSize: 11
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                            Layout.maximumWidth: Math.max(80, memCardCol.width * 0.56)
                        }
                    }

                    Text {
                        text: "Cached: " + monitorBridge.memCachedGb + " · Swap: " + monitorBridge.memSwapUsedGb + " / " + monitorBridge.memSwapTotalGb
                        color: appWin.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 5
                        radius: 2.5
                        color: appWin.pal.inputBg
                        Rectangle {
                            width: parent.width * Math.min(1.0, Math.max(0.0, monitorBridge.memUsagePct / 100.0))
                            height: parent.height
                            radius: 2.5
                            color: appWin.accentColor
                        }
                    }

                    Canvas {
                        id: memCanvas
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.reset()
                            ctx.fillStyle = appWin.chartBg
                            ctx.fillRect(0, 0, width, height)
                            var c = appWin.accentColor
                            perfRoot.drawSparkline(ctx, width, height, monitorBridge.memHistory, 100.0,
                                                   c.toString(), Qt.rgba(c.r, c.g, c.b, 0.28).toString(), Qt.rgba(c.r, c.g, c.b, 0.02).toString(), true)
                        }

                        MouseArea {
                            id: memHoverMa
                            anchors.fill: parent
                            hoverEnabled: true
                        }
                        Rectangle {
                            visible: memHoverMa.containsMouse && monitorBridge.memHistory.length > 0
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 6
                            width: memHoverTxt.implicitWidth + 12
                            height: 20
                            radius: 4
                            color: appWin.pal.bgCard
                            border.color: appWin.pal.borderHairline
                            border.width: 1
                            Text {
                                id: memHoverTxt
                                anchors.centerIn: parent
                                text: perfRoot.sampleSeriesAtX(monitorBridge.memHistory, memCanvas.width, memHoverMa.mouseX, "%")
                                color: appWin.pal.textPrimary
                                font.pixelSize: 10
                            }
                        }
                    }
                }
            }

            // ── 3. GPU Utilization Card ────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: appWin.pal.bgCard
                border.color: appWin.pal.borderHairline
                border.width: 1
                clip: true

                ColumnLayout {
                    id: gpuCardCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        MonitorVectorIcon { name: "gpu"; size: 15; color: appWin.pal.success }
                        Text {
                            text: "Graphics (" + monitorBridge.gpuVendor + ")"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Text {
                            text: monitorBridge.gpuAvailable ? (monitorBridge.gpuBusyPct.toFixed(0) + "%") : monitorBridge.gpuDriver
                            color: appWin.pal.success
                            font.pixelSize: 12
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                            Layout.maximumWidth: Math.max(60, gpuCardCol.width * 0.45)
                        }
                    }

                    Text {
                        text: monitorBridge.gpuDeviceName + " — " + monitorBridge.gpuTelemetryStatus
                        color: appWin.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        Canvas {
                            id: gpuCanvas
                            anchors.fill: parent
                            visible: monitorBridge.gpuAvailable
                            onPaint: {
                                if (!monitorBridge.gpuAvailable) return
                                var ctx = getContext("2d")
                                ctx.reset()
                                ctx.fillStyle = appWin.chartBg
                                ctx.fillRect(0, 0, width, height)
                                var s = appWin.pal.success
                                perfRoot.drawSparkline(ctx, width, height, monitorBridge.gpuHistory, 100.0,
                                                       s.toString(), Qt.rgba(s.r, s.g, s.b, 0.28).toString(), Qt.rgba(s.r, s.g, s.b, 0.02).toString(), true)
                            }
                        }

                        // Clear empty-telemetry notice when driver exposes scanout only
                        Rectangle {
                            anchors.fill: parent
                            visible: !monitorBridge.gpuAvailable
                            radius: 6
                            color: appWin.chartBg
                            border.color: appWin.pal.borderSubtle
                            border.width: 1

                            Column {
                                anchors.centerIn: parent
                                spacing: 4
                                MonitorVectorIcon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    name: "gpu"
                                    size: 20
                                    color: appWin.pal.textDisabled
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "Hardware busy % telemetry unavailable"
                                    color: appWin.pal.textSecondary
                                    font.pixelSize: 11
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: monitorBridge.gpuDriver + " active"
                                    color: appWin.pal.textDisabled
                                    font.pixelSize: 10
                                }
                            }
                        }
                    }
                }
            }

            // ── 4. Independent Storage & Network I/O Card ──────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 10
                color: appWin.pal.bgCard
                border.color: appWin.pal.borderHairline
                border.width: 1
                clip: true

                ColumnLayout {
                    id: ioCardCol
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 6

                    // Sub-section A: Disk I/O + Root FS
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        MonitorVectorIcon { name: "disk-io"; size: 14; color: appWin.pal.success }
                        Text {
                            text: "Disk I/O (/ " + monitorBridge.rootUsedGb + " / " + monitorBridge.rootTotalGb + ")"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Text {
                            text: "R " + monitorBridge.diskReadRate + " · W " + monitorBridge.diskWriteRate
                            color: appWin.pal.success
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.maximumWidth: Math.max(70, ioCardCol.width * 0.48)
                        }
                    }

                    Canvas {
                        id: diskCanvas
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.reset()
                            ctx.fillStyle = appWin.chartBg
                            ctx.fillRect(0, 0, width, height)
                            var rH = monitorBridge.diskReadHistory
                            var wH = monitorBridge.diskWriteHistory
                            var maxVal = 128.0
                            for (var i = 0; i < rH.length; ++i) maxVal = Math.max(maxVal, rH[i] * 1.2)
                            for (var j = 0; j < wH.length; ++j) maxVal = Math.max(maxVal, wH[j] * 1.2)
                            var s = appWin.pal.success
                            var a = appWin.accentColor
                            perfRoot.drawSparkline(ctx, width, height, rH, maxVal,
                                                   s.toString(), Qt.rgba(s.r, s.g, s.b, 0.25).toString(), Qt.rgba(s.r, s.g, s.b, 0.01).toString(), true)
                            perfRoot.drawSparkline(ctx, width, height, wH, maxVal,
                                                   a.toString(), Qt.rgba(a.r, a.g, a.b, 0.20).toString(), Qt.rgba(a.r, a.g, a.b, 0.01).toString(), false)
                        }
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: appWin.pal.borderSubtle }

                    // Sub-section B: Network I/O (independent scale)
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        MonitorVectorIcon { name: "network"; size: 14; color: appWin.pal.warning }
                        Text {
                            text: "Network (" + monitorBridge.netActiveInterface + ")"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        Row {
                            spacing: 4
                            MonitorVectorIcon { name: "arrow-down"; size: 10; color: appWin.pal.warning; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: monitorBridge.netRxRate; color: appWin.pal.warning; font.pixelSize: 10; anchors.verticalCenter: parent.verticalCenter }
                            MonitorVectorIcon { name: "arrow-up"; size: 10; color: appWin.pal.warning; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: monitorBridge.netTxRate; color: appWin.pal.warning; font.pixelSize: 10; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }

                    Canvas {
                        id: netCanvas
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.reset()
                            ctx.fillStyle = appWin.chartBg
                            ctx.fillRect(0, 0, width, height)
                            var rxH = monitorBridge.netRxHistory
                            var txH = monitorBridge.netTxHistory
                            var maxVal = 64.0
                            for (var i = 0; i < rxH.length; ++i) maxVal = Math.max(maxVal, rxH[i] * 1.2)
                            for (var j = 0; j < txH.length; ++j) maxVal = Math.max(maxVal, txH[j] * 1.2)
                            var w = appWin.pal.warning
                            var s = appWin.pal.success
                            perfRoot.drawSparkline(ctx, width, height, rxH, maxVal,
                                                   w.toString(), Qt.rgba(w.r, w.g, w.b, 0.25).toString(), Qt.rgba(w.r, w.g, w.b, 0.01).toString(), true)
                            perfRoot.drawSparkline(ctx, width, height, txH, maxVal,
                                                   s.toString(), Qt.rgba(s.r, s.g, s.b, 0.18).toString(), Qt.rgba(s.r, s.g, s.b, 0.01).toString(), false)
                        }
                    }
                }
            }
        }
    }
}
