// ============================================================================
// MonitorWindow.qml — Qt6 / QML Tinexus Activity Monitor
// Real-time Linux sysfs/procfs Telemetry & Process Management
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    width: 920
    height: 600
    minimumWidth: 780
    minimumHeight: 500
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Windowed
    title: "Activity Monitor"

    property int activeTab: 0 // 0: Processes, 1: Performance, 2: Services
    property var tabHistory: [0]
    property int historyIndex: 0
    property bool internalNav: false
    property int contextPid: -1
    property string contextName: ""
    property bool contextProtected: false

    function getTabTitle(tab) {
        switch (tab) {
            case 0: return "Processes"
            case 1: return "Performance"
            case 2: return "Services"
            default: return "Processes"
        }
    }

    function selectTab(tab) {
        if (activeTab === tab) return
        activeTab = tab
    }

    function goBack() {
        if (historyIndex > 0) {
            historyIndex--
            internalNav = true
            activeTab = tabHistory[historyIndex]
            internalNav = false
        }
    }

    function goForward() {
        if (historyIndex < tabHistory.length - 1) {
            historyIndex++
            internalNav = true
            activeTab = tabHistory[historyIndex]
            internalNav = false
        }
    }

    readonly property bool isDark: (typeof monitorBridge !== "undefined") ? monitorBridge.darkMode : true
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof monitorBridge !== "undefined") ? monitorBridge.accentIndex : 0)
    readonly property color accentColor: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color surfaceColor: pal.bgCanvas
    readonly property color toolbarColor: isDark ? "#22211E" : pal.bgSidebar
    readonly property color cardColor: pal.bgCard
    readonly property color cardAltColor: pal.bgSidebar
    readonly property color inputBg: pal.inputBg
    readonly property color trackBg: isDark ? "#131210" : pal.bgSidebar
    readonly property color chartBg: isDark ? "#131210" : "#F8F7F3"
    readonly property string chartGrid: isDark ? "rgba(244, 242, 237, 0.07)" : "rgba(26, 25, 23, 0.08)"

    onIsDarkChanged: {
        if (activeTab === 1) {
            Qt.callLater(repaintAllCharts)
        }
        if (typeof refreshCanvas !== "undefined") refreshCanvas.requestPaint()
        if (typeof searchIconCanvas !== "undefined") searchIconCanvas.requestPaint()
    }

    // Responsive proportional column widths
    readonly property int colWidthPid: 66
    readonly property int colWidthUser: 84
    readonly property int colWidthCpu: 74
    readonly property int colWidthMem: 86
    readonly property int colWidthDisk: 88
    readonly property int colWidthState: 86
    readonly property int colSpacing: 8
    readonly property int colWidthName: Math.max(180, procList.width - 24 - (colWidthPid + colWidthUser + colWidthCpu + colWidthMem + colWidthDisk + colWidthState + colSpacing * 6))

    onActiveTabChanged: {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.activeTab = activeTab
        }
        if (activeTab === 1) {
            Qt.callLater(repaintAllCharts)
        }
        if (!internalNav) {
            if (tabHistory.length === 0 || tabHistory[historyIndex] !== activeTab) {
                var nextHist = tabHistory.slice(0, historyIndex + 1)
                nextHist.push(activeTab)
                tabHistory = nextHist
                historyIndex = tabHistory.length - 1
            }
        }
    }

    onVisibleChanged: {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.isVisible = visible
        }
    }

    function repaintAllCharts() {
        if (typeof cpuCanvas !== "undefined") cpuCanvas.requestPaint()
        if (typeof memCanvas !== "undefined") memCanvas.requestPaint()
        if (typeof gpuCanvas !== "undefined") gpuCanvas.requestPaint()
        if (typeof ioCanvas !== "undefined") ioCanvas.requestPaint()
    }

    function drawSparkline(ctx, w, h, series, maxVal, strokeColor, fillTop, fillBot, drawGrid) {
        if (drawGrid) {
            ctx.strokeStyle = rootWindow.chartGrid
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

    Timer {
        interval: 1500
        running: rootWindow.visible && rootWindow.visibility !== Window.Minimized
        repeat: true
        onTriggered: monitorBridge.refresh()
    }

    RoundedWindowFrame {
        id: windowSurface
        cornerRadius: 12
        isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
        fillColor: rootWindow.pal.bgSidebar
        borderColor: rootWindow.pal.borderHairline
        borderWidth: isSharp ? 0 : 1

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // ── Left Dual-Layer Floating Sidebar ───────────────────────────
            Rectangle {
                Layout.preferredWidth: 218
                Layout.fillHeight: true
                color: rootWindow.pal.bgSidebar

                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: rootWindow.pal.borderHairline
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 10
                    radius: 14
                    color: rootWindow.pal.bgCard
                    border.color: rootWindow.pal.borderHairline
                    border.width: 1
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 10

                        // Draggable App Identity Header
                        Item {
                            Layout.fillWidth: true
                            height: 26

                            MouseArea {
                                anchors.fill: parent
                                onPressed: rootWindow.startSystemMove()
                            }

                            RowLayout {
                                anchors.fill: parent
                                spacing: 8

                                Image {
                                    width: 16
                                    height: 16
                                    source: "image://tinexus/utilities-system-monitor"
                                    sourceSize: Qt.size(32, 32)
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    Layout.alignment: Qt.AlignVCenter
                                    visible: status === Image.Ready
                                }

                                Text {
                                    text: "Activity Monitor"
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    Layout.alignment: Qt.AlignVCenter
                                }
                            }
                        }

                        // Hairline Divider
                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderSubtle
                        }

                        Text {
                            text: "TELEMETRY VIEWS"
                            color: rootWindow.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            Layout.leftMargin: 6
                        }

                        // Navigation Items
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Repeater {
                                model: [
                                    { label: "Processes",   icon: "utilities-system-monitor", tab: 0 },
                                    { label: "Performance", icon: "cpu",                      tab: 1 },
                                    { label: "Services",    icon: "preferences-system-services", tab: 2 }
                                ]

                                delegate: Rectangle {
                                    Layout.fillWidth: true
                                    height: 34
                                    radius: 8
                                    readonly property bool isSelected: rootWindow.activeTab === modelData.tab
                                    color: isSelected
                                           ? rootWindow.accentColor
                                           : (navMa.pressed ? rootWindow.pal.pressedFill : (navMa.containsMouse ? rootWindow.pal.hoverFill : "transparent"))
                                    border.color: isSelected ? rootWindow.pal.borderSubtle : "transparent"
                                    border.width: 1
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 8

                                        Image {
                                            width: 16
                                            height: 16
                                            source: "image://tinexus/" + modelData.icon
                                            sourceSize: Qt.size(16, 16)
                                            fillMode: Image.PreserveAspectFit
                                            Layout.alignment: Qt.AlignVCenter
                                        }

                                        Text {
                                            text: modelData.label
                                            color: isSelected ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                                            font.family: "Inter"
                                            font.pixelSize: 13
                                            font.weight: isSelected ? Font.DemiBold : Font.Normal
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                        }
                                    }

                                    MouseArea {
                                        id: navMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: rootWindow.selectTab(modelData.tab)
                                    }
                                }
                            }
                        }

                        Item { Layout.fillHeight: true }

                        // Subtle Live Summary Pill at Sidebar Footer
                        Rectangle {
                            Layout.fillWidth: true
                            height: 36
                            radius: 8
                            color: rootWindow.pal.bgCanvas
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 6

                                Rectangle {
                                    width: 6; height: 6; radius: 3
                                    color: rootWindow.pal.success
                                    Layout.alignment: Qt.AlignVCenter
                                }

                                Text {
                                    text: "CPU " + monitorBridge.cpuUsage.toFixed(0) + "%"
                                    color: rootWindow.pal.textPrimary
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: monitorBridge.cpuTemperatureStr
                                    color: rootWindow.pal.textSecondary
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 10
                                }
                            }
                        }
                    }
                }
            }

            // ── Right Content Area ─────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: rootWindow.surfaceColor

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // ── Top < > Navigation Breadcrumb Header & Controls ────
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 48
                        z: 10

                        Rectangle {
                            anchors.fill: parent
                            color: rootWindow.pal.bgSidebar
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        MouseArea {
                            anchors.fill: parent
                            onPressed: rootWindow.startSystemMove()
                            onDoubleClicked: {
                                if (rootWindow.visibility === Window.Maximized) {
                                    rootWindow.showNormal()
                                } else {
                                    rootWindow.showMaximized()
                                }
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 14
                            spacing: 12

                            // < > Navigation History Buttons
                            Row {
                                spacing: 4
                                Layout.alignment: Qt.AlignVCenter

                                Rectangle {
                                    width: 24; height: 24; radius: 6
                                    color: backArea.pressed ? rootWindow.pal.pressedFill : (backArea.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                    border.color: rootWindow.pal.borderHairline
                                    border.width: 1
                                    opacity: rootWindow.historyIndex > 0 ? 1.0 : 0.35

                                    Text {
                                        anchors.centerIn: parent
                                        text: "‹"
                                        color: rootWindow.pal.textPrimary
                                        font.pixelSize: 16
                                        font.bold: true
                                    }

                                    MouseArea {
                                        id: backArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: rootWindow.historyIndex > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: rootWindow.goBack()
                                    }
                                }

                                Rectangle {
                                    width: 24; height: 24; radius: 6
                                    color: fwdArea.pressed ? rootWindow.pal.pressedFill : (fwdArea.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                    border.color: rootWindow.pal.borderHairline
                                    border.width: 1
                                    opacity: rootWindow.historyIndex < rootWindow.tabHistory.length - 1 ? 1.0 : 0.35

                                    Text {
                                        anchors.centerIn: parent
                                        text: "›"
                                        color: rootWindow.pal.textPrimary
                                        font.pixelSize: 16
                                        font.bold: true
                                    }

                                    MouseArea {
                                        id: fwdArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: rootWindow.historyIndex < rootWindow.tabHistory.length - 1 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: rootWindow.goForward()
                                    }
                                }
                            }

                            // Breadcrumb Header
                            Row {
                                spacing: 5
                                Layout.alignment: Qt.AlignVCenter

                                Text {
                                    text: "Activity Monitor"
                                    color: rootWindow.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: "›"
                                    color: rootWindow.pal.textDisabled
                                    font.pixelSize: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: rootWindow.getTabTitle(rootWindow.activeTab)
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }

                            Item { Layout.fillWidth: true }

                            // Live CPU/Temp Pill & Refresh
                            Row {
                                spacing: 8
                                Layout.alignment: Qt.AlignVCenter

                                Rectangle {
                                    height: 24
                                    width: liveMetaRow.implicitWidth + 16
                                    radius: 12
                                    color: rootWindow.isDark ? Qt.rgba(0, 0, 0, 0.34) : rootWindow.pal.bgCanvas
                                    border.color: rootWindow.pal.borderHairline
                                    border.width: 1
                                    anchors.verticalCenter: parent.verticalCenter

                                    Row {
                                        id: liveMetaRow
                                        anchors.centerIn: parent
                                        spacing: 6

                                        Rectangle {
                                            id: liveStatusDot
                                            width: 6
                                            height: 6
                                            radius: 3
                                            color: rootWindow.pal.success
                                            opacity: 0.92
                                            anchors.verticalCenter: parent.verticalCenter

                                            SequentialAnimation {
                                                id: livePulseAnim
                                                NumberAnimation { target: liveStatusDot; property: "opacity"; to: 0.45; duration: 140; easing.type: Easing.InCubic }
                                                NumberAnimation { target: liveStatusDot; property: "opacity"; to: 0.95; duration: 220; easing.type: Easing.OutCubic }
                                            }
                                            Connections {
                                                target: monitorBridge
                                                function onTelemetryChanged() {
                                                    if (rootWindow.visible && rootWindow.visibility !== Window.Minimized && !livePulseAnim.running) {
                                                        livePulseAnim.restart();
                                                    }
                                                }
                                            }
                                        }

                                        Text {
                                            text: "CPU " + monitorBridge.cpuUsage.toFixed(0) + "%  ·  " + monitorBridge.cpuTemperatureStr
                                            color: rootWindow.pal.textSecondary
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 10
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                    }
                                }

                                Rectangle {
                                    width: 26
                                    height: 26
                                    radius: 6
                                    color: refreshMa.pressed ? rootWindow.pal.pressedFill : (refreshMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                    anchors.verticalCenter: parent.verticalCenter

                                    Canvas {
                                        id: refreshCanvas
                                        anchors.centerIn: parent
                                        width: 14
                                        height: 14
                                        opacity: 0.88
                                        onPaint: {
                                            var ctx = getContext("2d")
                                            ctx.clearRect(0, 0, width, height)
                                            ctx.strokeStyle = rootWindow.pal.textPrimary.toString()
                                            ctx.fillStyle = rootWindow.pal.textPrimary.toString()
                                            ctx.lineWidth = 1.6
                                            ctx.lineCap = "round"
                                            ctx.beginPath()
                                            ctx.arc(7, 7, 4.6, -Math.PI * 0.25, Math.PI * 1.45, false)
                                            ctx.stroke()
                                            ctx.beginPath()
                                            ctx.moveTo(11.3, 2.7)
                                            ctx.lineTo(12.2, 6.2)
                                            ctx.lineTo(8.7, 5.4)
                                            ctx.closePath()
                                            ctx.fill()
                                        }
                                    }

                                    MouseArea {
                                        id: refreshMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: monitorBridge.refresh()
                                    }
                                }

                                WindowControls {
                                    targetWindow: rootWindow
                                    isDark: rootWindow.isDark
                                    accentIndex: (typeof monitorBridge !== "undefined") ? monitorBridge.accentIndex : 0
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }
                        }
                    }

                    // Action Error Banner (EPERM / PID-reuse / safety rejection)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: monitorBridge.actionError !== "" ? 34 : 0
                        visible: monitorBridge.actionError !== ""
                        color: Qt.rgba(rootWindow.pal.error.r, rootWindow.pal.error.g, rootWindow.pal.error.b, 0.14)
                        border.color: rootWindow.pal.error
                        border.width: 1
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 12
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: monitorBridge.actionError
                                color: rootWindow.pal.error
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                Layout.preferredWidth: 56
                                Layout.preferredHeight: 22
                                radius: 5
                                color: errCloseMa.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill
                                border.color: rootWindow.pal.borderHairline
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    text: "Dismiss"
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                }
                                MouseArea {
                                    id: errCloseMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: monitorBridge.clearActionError()
                                }
                            }
                        }
                    }

            // ── Tab 0: Processes ────────────────────────────────────
            Item {
                id: processesView
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: opacity > 0.01
                opacity: rootWindow.activeTab === 0 ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    // Filter & Action Toolbar
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        // Search Box
                        Rectangle {
                            Layout.preferredWidth: 250
                            Layout.preferredHeight: 30
                            radius: 8
                            color: rootWindow.inputBg
                            border.color: searchInput.activeFocus ? rootWindow.acc.focus_ring : rootWindow.pal.borderHairline
                            border.width: searchInput.activeFocus ? 2 : 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 9
                                anchors.rightMargin: 8
                                spacing: 6

                                Canvas {
                                    id: searchIconCanvas
                                    width: 13
                                    height: 13
                                    Layout.alignment: Qt.AlignVCenter
                                    onPaint: {
                                        var ctx = getContext("2d")
                                        ctx.clearRect(0, 0, width, height)
                                        ctx.strokeStyle = rootWindow.pal.textSecondary.toString()
                                        ctx.lineWidth = 1.5
                                        ctx.lineCap = "round"
                                        ctx.beginPath()
                                        ctx.arc(5.5, 5.5, 3.8, 0, Math.PI * 2, false)
                                        ctx.stroke()
                                        ctx.beginPath()
                                        ctx.moveTo(8.4, 8.4)
                                        ctx.lineTo(11.6, 11.6)
                                        ctx.stroke()
                                    }
                                }

                                TextInput {
                                    id: searchInput
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    verticalAlignment: TextInput.AlignVCenter
                                    clip: true

                                    Text {
                                        anchors.fill: parent
                                        text: "Filter by name, command, or PID..."
                                        color: rootWindow.pal.textDisabled
                                        font.family: "Inter"
                                        font.pixelSize: 12
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideRight
                                        visible: !searchInput.text
                                    }

                                    onTextChanged: monitorBridge.searchQuery = text
                                }

                                Rectangle {
                                    width: 18
                                    height: 18
                                    radius: 9
                                    color: clearSearchMa.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                                    visible: searchInput.text.length > 0

                                    Text {
                                        anchors.centerIn: parent
                                        text: "×"
                                        color: rootWindow.pal.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                    }

                                    MouseArea {
                                        id: clearSearchMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: searchInput.text = ""
                                    }
                                }
                            }
                        }

                        // Category Filter Pills
                        Rectangle {
                            Layout.preferredWidth: 234
                            Layout.preferredHeight: 30
                            radius: 8
                            color: rootWindow.trackBg
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            Row {
                                anchors.fill: parent
                                anchors.margins: 2
                                spacing: 2

                                Repeater {
                                    model: [
                                        { label: "All", cat: 0 },
                                        { label: "My Procs", cat: 1 },
                                        { label: "System", cat: 2 }
                                    ]

                                    Rectangle {
                                        width: (parent.width - 4) / 3
                                        height: parent.height
                                        radius: 6
                                        color: monitorBridge.category === modelData.cat ? rootWindow.accentColor : "transparent"

                                        Text {
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: monitorBridge.category === modelData.cat ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            font.weight: monitorBridge.category === modelData.cat ? Font.Medium : Font.Normal
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: monitorBridge.category = modelData.cat
                                        }
                                    }
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: monitorBridge.processCount + " Processes"
                            color: rootWindow.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignVCenter
                        }

                        // Inspect Button
                        Rectangle {
                            Layout.preferredWidth: 74
                            Layout.preferredHeight: 28
                            radius: 7
                            color: monitorBridge.selectedPid > 0 ? (inspectBtnMa.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill) : "transparent"
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1
                            opacity: monitorBridge.selectedPid > 0 ? 1.0 : 0.4

                            Text {
                                anchors.centerIn: parent
                                text: "Inspect"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: inspectBtnMa
                                anchors.fill: parent
                                enabled: monitorBridge.selectedPid > 0
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: monitorBridge.inspectProcess(monitorBridge.selectedPid)
                            }
                        }

                        // Quit Process Button
                        Rectangle {
                            Layout.preferredWidth: 88
                            Layout.preferredHeight: 28
                            radius: 7
                            color: monitorBridge.selectedPid > 0 ? (endMa.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill) : "transparent"
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1
                            opacity: monitorBridge.selectedPid > 0 ? 1.0 : 0.4

                            Text {
                                anchors.centerIn: parent
                                text: "Quit Process"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: endMa
                                anchors.fill: parent
                                enabled: monitorBridge.selectedPid > 0
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: monitorBridge.openKillDialog(false)
                            }
                        }

                        // Force Quit Button
                        Rectangle {
                            Layout.preferredWidth: 84
                            Layout.preferredHeight: 28
                            radius: 7
                            color: monitorBridge.selectedPid > 0 ? (forceMa.containsMouse ? rootWindow.pal.error : Qt.rgba(rootWindow.pal.error.r, rootWindow.pal.error.g, rootWindow.pal.error.b, 0.16)) : "transparent"
                            border.color: monitorBridge.selectedPid > 0 ? rootWindow.pal.error : rootWindow.pal.borderHairline
                            border.width: 1
                            opacity: monitorBridge.selectedPid > 0 ? 1.0 : 0.4

                            Text {
                                anchors.centerIn: parent
                                text: "Force Quit"
                                color: (monitorBridge.selectedPid > 0 && forceMa.containsMouse) ? "#FFFFFF" : rootWindow.pal.error
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: forceMa
                                anchors.fill: parent
                                enabled: monitorBridge.selectedPid > 0
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: monitorBridge.openKillDialog(true)
                            }
                        }
                    }

                    // Process Table Card
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 10
                        color: rootWindow.cardColor
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        clip: true

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 0

                            // Table Header
                            Rectangle {
                                Layout.fillWidth: true
                                height: 32
                                color: rootWindow.cardAltColor

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: rootWindow.pal.borderHairline
                                }

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: rootWindow.colSpacing

                                    Component {
                                        id: headerColComp
                                        Item {
                                            property string title
                                            property string colKey
                                            height: parent ? parent.height : 32

                                            Row {
                                                anchors.fill: parent
                                                spacing: 4

                                                Text {
                                                    text: title
                                                    color: monitorBridge.sortColumn === colKey ? rootWindow.accentColor : rootWindow.pal.textSecondary
                                                    font.family: "Inter"
                                                    font.pixelSize: 11
                                                    font.weight: Font.DemiBold
                                                    anchors.verticalCenter: parent.verticalCenter
                                                }

                                                Text {
                                                    text: monitorBridge.sortColumn === colKey ? (monitorBridge.sortAscending ? "▲" : "▼") : ""
                                                    color: rootWindow.accentColor
                                                    font.pixelSize: 9
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    visible: monitorBridge.sortColumn === colKey
                                                }
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: monitorBridge.toggleSort(colKey)
                                            }
                                        }
                                    }

                                    Loader {
                                        width: rootWindow.colWidthName; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "Process Name"; item.colKey = "name"; }
                                    }
                                    Loader {
                                        width: rootWindow.colWidthPid; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "PID"; item.colKey = "pid"; }
                                    }
                                    Loader {
                                        width: rootWindow.colWidthUser; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "User"; item.colKey = "user"; }
                                    }
                                    Loader {
                                        width: rootWindow.colWidthCpu; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "% CPU"; item.colKey = "cpu"; }
                                    }
                                    Loader {
                                        width: rootWindow.colWidthMem; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "Memory"; item.colKey = "memory"; }
                                    }
                                    Loader {
                                        width: rootWindow.colWidthDisk; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "Disk I/O"; item.colKey = "disk"; }
                                    }
                                    Loader {
                                        width: rootWindow.colWidthState; height: parent.height
                                        sourceComponent: headerColComp
                                        onLoaded: { item.title = "State"; item.colKey = "state"; }
                                    }
                                }
                            }

                            // Table Rows ListView
                            ListView {
                                id: procList
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: monitorBridge.processes
                                boundsBehavior: Flickable.StopAtBounds

                                property real savedContentY: 0
                                onContentYChanged: {
                                    if (moving || dragging || flicking) {
                                        savedContentY = contentY
                                    }
                                }

                                Connections {
                                    target: monitorBridge
                                    function onProcessesChanged() {
                                        if (procList.savedContentY > 0 && !(procList.moving || procList.dragging || procList.flicking)) {
                                            var targetY = procList.savedContentY
                                            Qt.callLater(function() {
                                                if (procList.contentHeight > procList.height) {
                                                    procList.contentY = Math.min(targetY, procList.contentHeight - procList.height)
                                                }
                                            })
                                        }
                                    }
                                }

                                delegate: Rectangle {
                                    id: procRow
                                    width: procList.width
                                    height: 30
                                    color: {
                                        if (modelData.pid === monitorBridge.selectedPid) return rootWindow.accentColor
                                        if (rowMa.containsMouse) return rootWindow.pal.hoverFill
                                        return index % 2 === 0 ? "transparent" : (rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.018) : Qt.rgba(0, 0, 0, 0.02))
                                    }
                                    Behavior on color { ColorAnimation { duration: 100; easing.type: Easing.OutCubic } }

                                    MouseArea {
                                        id: rowMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            procContextMenu.visible = false
                                            monitorBridge.selectProcess(modelData.pid)
                                            if (mouse.button === Qt.RightButton) {
                                                rootWindow.contextPid = modelData.pid
                                                rootWindow.contextName = modelData.name
                                                rootWindow.contextProtected = modelData.isProtected
                                                var pt = rowMa.mapToItem(processesView, mouse.x, mouse.y)
                                                procContextMenu.x = Math.min(pt.x, processesView.width - procContextMenu.width - 10)
                                                procContextMenu.y = Math.min(pt.y, processesView.height - procContextMenu.height - 10)
                                                procContextMenu.visible = true
                                            }
                                        }
                                        onDoubleClicked: function(mouse) {
                                            if (mouse.button === Qt.LeftButton) {
                                                monitorBridge.inspectProcess(modelData.pid)
                                            }
                                        }
                                    }

                                    Row {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: rootWindow.colSpacing

                                        Item {
                                            width: rootWindow.colWidthName
                                            height: parent.height
                                            clip: true

                                            Row {
                                                anchors.fill: parent
                                                spacing: 8

                                                Item {
                                                    width: 16
                                                    height: 16
                                                    anchors.verticalCenter: parent.verticalCenter

                                                    Image {
                                                        id: procIcon
                                                        anchors.fill: parent
                                                        sourceSize.width: 32
                                                        sourceSize.height: 32
                                                        fillMode: Image.PreserveAspectFit
                                                        asynchronous: true
                                                        smooth: true
                                                        source: {
                                                            var nm = modelData.iconName || modelData.name
                                                            return nm ? ("image://tinexus/" + nm.toLowerCase()) : "image://tinexus/application-x-executable"
                                                        }
                                                        visible: status === Image.Ready
                                                    }

                                                    Image {
                                                        anchors.fill: parent
                                                        sourceSize.width: 32
                                                        sourceSize.height: 32
                                                        fillMode: Image.PreserveAspectFit
                                                        visible: !procIcon.visible
                                                        source: modelData.isProtected
                                                                ? "image://tinexus/security-high-symbolic"
                                                                : (modelData.isSystem
                                                                   ? "image://tinexus/preferences-system-services"
                                                                   : "image://tinexus/application-x-executable")
                                                        opacity: 0.85
                                                    }
                                                }

                                                Text {
                                                    width: parent.width - 26
                                                    text: modelData.name
                                                    color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                                                    font.family: "Inter"
                                                    font.pixelSize: 12
                                                    font.weight: modelData.pid === monitorBridge.selectedPid ? Font.Medium : Font.Normal
                                                    elide: Text.ElideRight
                                                    anchors.verticalCenter: parent.verticalCenter
                                                }
                                            }
                                        }

                                        Text {
                                            width: rootWindow.colWidthPid
                                            text: modelData.pid
                                            color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 11
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Text {
                                            width: rootWindow.colWidthUser
                                            text: modelData.user
                                            color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Text {
                                            width: rootWindow.colWidthCpu
                                            text: modelData.cpuStr
                                            color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : (modelData.cpu > 10.0 ? rootWindow.pal.error : rootWindow.pal.textPrimary)
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 11
                                            font.weight: modelData.cpu > 5.0 ? Font.Medium : Font.Normal
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Text {
                                            width: rootWindow.colWidthMem
                                            text: modelData.rssStr
                                            color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 11
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Text {
                                            width: rootWindow.colWidthDisk
                                            text: modelData.diskStr
                                            color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 11
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Text {
                                            width: rootWindow.colWidthState
                                            text: modelData.state
                                            color: modelData.pid === monitorBridge.selectedPid ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                            anchors.verticalCenter: parent.verticalCenter
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Right-click backdrop dismiss
                MouseArea {
                    anchors.fill: parent
                    visible: procContextMenu.visible
                    z: 20
                    onClicked: procContextMenu.visible = false
                }

                // Floating Context Menu
                Rectangle {
                    id: procContextMenu
                    visible: false
                    width: 196
                    height: menuCol.implicitHeight + 12
                    radius: 9
                    color: rootWindow.cardColor
                    border.color: rootWindow.pal.borderHairline
                    border.width: 1
                    z: 30

                    Column {
                        id: menuCol
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 2

                        Rectangle {
                            width: parent.width
                            height: 28
                            radius: 6
                            color: ctxInspectMa.containsMouse ? rootWindow.accentColor : "transparent"
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                text: "Inspect Process..."
                                color: ctxInspectMa.containsMouse ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: ctxInspectMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    procContextMenu.visible = false
                                    monitorBridge.inspectProcess(rootWindow.contextPid)
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 28
                            radius: 6
                            color: (!rootWindow.contextProtected && ctxQuitMa.containsMouse) ? rootWindow.accentColor : "transparent"
                            opacity: rootWindow.contextProtected ? 0.45 : 1.0
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                text: "Quit Process (SIGTERM)"
                                color: (!rootWindow.contextProtected && ctxQuitMa.containsMouse) ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: ctxQuitMa
                                anchors.fill: parent
                                enabled: !rootWindow.contextProtected
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    procContextMenu.visible = false
                                    monitorBridge.selectProcess(rootWindow.contextPid)
                                    monitorBridge.openKillDialog(false)
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 28
                            radius: 6
                            color: (!rootWindow.contextProtected && ctxKillMa.containsMouse) ? rootWindow.pal.error : "transparent"
                            opacity: rootWindow.contextProtected ? 0.45 : 1.0
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                text: "Force Quit (SIGKILL)"
                                color: rootWindow.contextProtected ? rootWindow.pal.textDisabled : (ctxKillMa.containsMouse ? "#FFFFFF" : rootWindow.pal.error)
                                font.family: "Inter"
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: ctxKillMa
                                anchors.fill: parent
                                enabled: !rootWindow.contextProtected
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    procContextMenu.visible = false
                                    monitorBridge.selectProcess(rootWindow.contextPid)
                                    monitorBridge.openKillDialog(true)
                                }
                            }
                        }
                    }
                }
            }

            // ── Tab 1: Performance Telemetry ────────────────────────
            Item {
                id: performanceView
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: opacity > 0.01
                opacity: rootWindow.activeTab === 1 ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    // Top Hardware Telemetry Strip (Genuine sysfs/procfs readouts)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        radius: 9
                        color: rootWindow.cardColor
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 18

                            Text {
                                text: "TEMP  " + monitorBridge.cpuTemperatureStr
                                color: rootWindow.accentColor
                                font.family: "JetBrains Mono"
                                font.pixelSize: 11
                            }
                            Text {
                                text: "GPU  " + (monitorBridge.gpuAvailable ? (monitorBridge.gpuBusyPct.toFixed(0) + "%") : monitorBridge.gpuDriver)
                                color: rootWindow.pal.success
                                font.family: "JetBrains Mono"
                                font.pixelSize: 11
                            }
                            Text {
                                text: monitorBridge.hasBattery
                                      ? ("PWR  " + monitorBridge.batteryPercent + "% (" + monitorBridge.powerStatus + (monitorBridge.powerWatts > 0 ? (", " + monitorBridge.powerWatts.toFixed(1) + "W") : "") + ")")
                                      : "PWR  AC Supply"
                                color: rootWindow.pal.warning
                                font.family: "JetBrains Mono"
                                font.pixelSize: 11
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: "NIC  " + monitorBridge.netActiveInterface + "   ·   " + monitorBridge.diskIops + " IOPS"
                                color: rootWindow.pal.textSecondary
                                font.family: "JetBrains Mono"
                                font.pixelSize: 11
                            }
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        columns: 2
                        rowSpacing: 12
                        columnSpacing: 12

                        // 1. CPU & Per-Core Card
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 10
                            color: rootWindow.cardColor
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Processor (CPU)"
                                        color: rootWindow.pal.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: monitorBridge.cpuUsage.toFixed(1) + "%"
                                        color: rootWindow.accentColor
                                        font.family: "JetBrains Mono"
                                        font.pixelSize: 14
                                        font.weight: Font.Bold
                                    }
                                }

                                Text {
                                    text: monitorBridge.cpuModel + " (" + monitorBridge.cpuCoresCount + " Cores)"
                                    color: rootWindow.pal.textSecondary
                                    font.family: "Inter"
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
                                        ctx.fillStyle = rootWindow.chartBg
                                        ctx.fillRect(0, 0, width, height)
                                        var c = rootWindow.accentColor
                                        rootWindow.drawSparkline(ctx, width, height, monitorBridge.cpuHistory, 100.0,
                                                                 c.toString(), Qt.rgba(c.r, c.g, c.b, 0.32).toString(), Qt.rgba(c.r, c.g, c.b, 0.02).toString(), true)
                                    }
                                    Connections {
                                        target: monitorBridge
                                        function onHistoryChanged() {
                                            if (rootWindow.activeTab === 1) cpuCanvas.requestPaint()
                                        }
                                    }
                                }

                                // Per-Core Live Bars
                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 16
                                    spacing: 4
                                    Repeater {
                                        model: monitorBridge.coreUsages
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 6
                                            radius: 3
                                            color: rootWindow.inputBg
                                            Rectangle {
                                                width: parent.width * Math.min(1.0, Math.max(0.0, modelData.usage / 100.0))
                                                height: parent.height
                                                radius: 3
                                                color: modelData.usage > 80 ? rootWindow.pal.error : rootWindow.accentColor
                                                Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                                                Behavior on color { ColorAnimation { duration: 180; easing.type: Easing.OutCubic } }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // 2. Real Memory & Swap Card
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 10
                            color: rootWindow.cardColor
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Physical Memory (RAM)"
                                        color: rootWindow.pal.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: monitorBridge.memUsedGb + " / " + monitorBridge.memTotalGb + " (" + monitorBridge.memUsagePct.toFixed(0) + "%)"
                                        color: rootWindow.isDark ? "#C084FC" : "#7C3AED"
                                        font.family: "JetBrains Mono"
                                        font.pixelSize: 12
                                        font.weight: Font.Bold
                                    }
                                }

                                Text {
                                    text: "Cached: " + monitorBridge.memCachedGb + "   ·   Swap: " + monitorBridge.memSwapUsedGb + " / " + monitorBridge.memSwapTotalGb
                                    color: rootWindow.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 6
                                    radius: 3
                                    color: rootWindow.inputBg
                                    Rectangle {
                                        width: parent.width * Math.min(1.0, Math.max(0.0, monitorBridge.memUsagePct / 100.0))
                                        height: parent.height
                                        radius: 3
                                        color: rootWindow.isDark ? "#A855F7" : "#7C3AED"
                                        Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                                    }
                                }

                                Canvas {
                                    id: memCanvas
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    onPaint: {
                                        var ctx = getContext("2d")
                                        ctx.reset()
                                        ctx.fillStyle = rootWindow.chartBg
                                        ctx.fillRect(0, 0, width, height)
                                        var strokeCol = rootWindow.isDark ? "#A855F7" : "#7C3AED"
                                        rootWindow.drawSparkline(ctx, width, height, monitorBridge.memHistory, 100.0,
                                                                 strokeCol, "rgba(168, 85, 247, 0.30)", "rgba(168, 85, 247, 0.02)", true)
                                    }
                                    Connections {
                                        target: monitorBridge
                                        function onHistoryChanged() {
                                            if (rootWindow.activeTab === 1) memCanvas.requestPaint()
                                        }
                                    }
                                }
                            }
                        }

                        // 3. GPU Utilization Card
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 10
                            color: rootWindow.cardColor
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Graphics (" + monitorBridge.gpuVendor + ")"
                                        color: rootWindow.pal.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: monitorBridge.gpuAvailable ? (monitorBridge.gpuBusyPct.toFixed(0) + "%") : monitorBridge.gpuDriver
                                        color: rootWindow.pal.success
                                        font.family: "JetBrains Mono"
                                        font.pixelSize: 13
                                        font.weight: Font.Bold
                                    }
                                }

                                Text {
                                    text: monitorBridge.gpuDeviceName + " — " + monitorBridge.gpuTelemetryStatus
                                    color: rootWindow.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Canvas {
                                    id: gpuCanvas
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    onPaint: {
                                        var ctx = getContext("2d")
                                        ctx.reset()
                                        ctx.fillStyle = rootWindow.chartBg
                                        ctx.fillRect(0, 0, width, height)
                                        var s = rootWindow.pal.success
                                        rootWindow.drawSparkline(ctx, width, height, monitorBridge.gpuHistory, 100.0,
                                                                 s.toString(), Qt.rgba(s.r, s.g, s.b, 0.30).toString(), Qt.rgba(s.r, s.g, s.b, 0.02).toString(), true)
                                    }
                                    Connections {
                                        target: monitorBridge
                                        function onHistoryChanged() {
                                            if (rootWindow.activeTab === 1) gpuCanvas.requestPaint()
                                        }
                                    }
                                }
                            }
                        }

                        // 4. Storage & Network I/O Card
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 10
                            color: rootWindow.cardColor
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: "Disk & Network I/O"
                                        color: rootWindow.pal.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: "↓ " + monitorBridge.netRxRate + "  ↑ " + monitorBridge.netTxRate
                                        color: rootWindow.pal.warning
                                        font.family: "JetBrains Mono"
                                        font.pixelSize: 11
                                        font.weight: Font.Bold
                                    }
                                }

                                Text {
                                    text: "Disk R: " + monitorBridge.diskReadRate + "  W: " + monitorBridge.diskWriteRate + " (" + monitorBridge.diskIops + " IOPS)"
                                    color: rootWindow.pal.textSecondary
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Canvas {
                                    id: ioCanvas
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    onPaint: {
                                        var ctx = getContext("2d")
                                        ctx.reset()
                                        ctx.fillStyle = rootWindow.chartBg
                                        ctx.fillRect(0, 0, width, height)

                                        var netH = monitorBridge.netHistory
                                        var diskH = monitorBridge.diskHistory
                                        var maxVal = 250.0
                                        for (var i = 0; i < netH.length; ++i) {
                                            if (netH[i] * 1.2 > maxVal) maxVal = netH[i] * 1.2
                                        }
                                        for (var j = 0; j < diskH.length; ++j) {
                                            if (diskH[j] * 1.2 > maxVal) maxVal = diskH[j] * 1.2
                                        }
                                        var s = rootWindow.pal.success
                                        var w = rootWindow.pal.warning
                                        rootWindow.drawSparkline(ctx, width, height, diskH, maxVal,
                                                                 s.toString(), Qt.rgba(s.r, s.g, s.b, 0.26).toString(), Qt.rgba(s.r, s.g, s.b, 0.01).toString(), true)
                                        rootWindow.drawSparkline(ctx, width, height, netH, maxVal,
                                                                 w.toString(), Qt.rgba(w.r, w.g, w.b, 0.24).toString(), Qt.rgba(w.r, w.g, w.b, 0.01).toString(), false)
                                    }
                                    Connections {
                                        target: monitorBridge
                                        function onHistoryChanged() {
                                            if (rootWindow.activeTab === 1) ioCanvas.requestPaint()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Tab 2: Supervised Services ──────────────────────────
            Item {
                id: servicesView
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: opacity > 0.01
                opacity: rootWindow.activeTab === 2 ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "Supervised Platform Services (tinexus-serviced)"
                            color: rootWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: monitorBridge.services.length + " Daemons"
                            color: rootWindow.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 12
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 10
                        color: rootWindow.cardColor
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        clip: true

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 0

                            Rectangle {
                                Layout.fillWidth: true
                                height: 32
                                color: rootWindow.cardAltColor

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 8

                                    Text { Layout.preferredWidth: 185; text: "Service Name"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11; font.weight: Font.DemiBold }
                                    Text { Layout.fillWidth: true; text: "Role & Architecture Layer"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11; font.weight: Font.DemiBold }
                                    Text { Layout.preferredWidth: 100; text: "Process ID"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11; font.weight: Font.DemiBold }
                                    Text { Layout.preferredWidth: 90; text: "Status"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11; font.weight: Font.DemiBold }
                                    Text { Layout.preferredWidth: 88; text: "Action"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11; font.weight: Font.DemiBold }
                                }
                            }

                            ListView {
                                id: svcsList
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: monitorBridge.services

                                delegate: Rectangle {
                                    width: svcsList.width
                                    height: 36
                                    color: index % 2 === 0 ? "transparent" : (rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.018) : Qt.rgba(0, 0, 0, 0.02))

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 8

                                        RowLayout {
                                            Layout.preferredWidth: 185
                                            spacing: 8

                                            Image {
                                                width: 15
                                                height: 15
                                                source: modelData.isProtected ? "image://tinexus/security-high-symbolic" : "image://tinexus/preferences-system-services"
                                                sourceSize: Qt.size(30, 30)
                                                fillMode: Image.PreserveAspectFit
                                            }

                                            Text {
                                                text: modelData.name
                                                color: rootWindow.pal.textPrimary
                                                font.family: "Inter"
                                                font.pixelSize: 12
                                                font.weight: Font.Medium
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.role
                                            color: rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }

                                        Text {
                                            Layout.preferredWidth: 100
                                            text: modelData.pidStr
                                            color: modelData.active ? rootWindow.accentColor : rootWindow.pal.textDisabled
                                            font.family: "JetBrains Mono"
                                            font.pixelSize: 11
                                        }

                                        Rectangle {
                                            Layout.preferredWidth: 82
                                            Layout.preferredHeight: 20
                                            radius: 10
                                            color: modelData.active
                                                   ? Qt.rgba(rootWindow.pal.success.r, rootWindow.pal.success.g, rootWindow.pal.success.b, 0.14)
                                                   : Qt.rgba(rootWindow.pal.warning.r, rootWindow.pal.warning.g, rootWindow.pal.warning.b, 0.14)
                                            border.color: modelData.active ? rootWindow.pal.success : rootWindow.pal.warning
                                            border.width: 1

                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.status
                                                color: modelData.active ? rootWindow.pal.success : rootWindow.pal.warning
                                                font.family: "Inter"
                                                font.pixelSize: 10
                                                font.weight: Font.Bold
                                            }
                                        }

                                        Rectangle {
                                            id: restartBtn
                                            Layout.preferredWidth: 82
                                            Layout.preferredHeight: 24
                                            radius: 6
                                            readonly property bool restartEnabled: !modelData.isProtected && (modelData.canRestart === true)
                                            color: !restartBtn.restartEnabled ? "transparent" : (rstMa.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill)
                                            border.color: rootWindow.pal.borderHairline
                                            border.width: 1
                                            opacity: restartBtn.restartEnabled ? 1.0 : 0.45

                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.isProtected ? "Protected" : (modelData.canRestart === true ? "Restart" : "Managed")
                                                color: restartBtn.restartEnabled ? rootWindow.pal.textPrimary : rootWindow.pal.textDisabled
                                                font.family: "Inter"
                                                font.pixelSize: 10
                                                font.weight: Font.Medium
                                            }

                                        MouseArea {
                                            id: rstMa
                                            anchors.fill: parent
                                            enabled: restartBtn.restartEnabled
                                            hoverEnabled: true
                                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                            onClicked: monitorBridge.restartService(modelData.name)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            }
            }
        }
        }

        // ── Process Inspect Modal ───────────────────────────────────
        Rectangle {
            id: inspectModal
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, rootWindow.isDark ? 0.60 : 0.35)
            opacity: monitorBridge.inspectModalOpen ? 1.0 : 0.0
            visible: opacity > 0.01
            z: 90
            Behavior on opacity { NumberAnimation { duration: monitorBridge.inspectModalOpen ? 160 : 110; easing.type: monitorBridge.inspectModalOpen ? Easing.OutCubic : Easing.InCubic } }

            MouseArea {
                anchors.fill: parent
                enabled: monitorBridge.inspectModalOpen
                onClicked: monitorBridge.closeInspectModal()
            }

            Rectangle {
                anchors.centerIn: parent
                width: 490
                height: 360
                radius: 12
                color: rootWindow.cardColor
                border.color: rootWindow.pal.borderHairline
                border.width: 1
                scale: monitorBridge.inspectModalOpen ? 1.0 : 0.96
                Behavior on scale { NumberAnimation { duration: monitorBridge.inspectModalOpen ? 160 : 110; easing.type: monitorBridge.inspectModalOpen ? Easing.OutCubic : Easing.InCubic } }

                MouseArea { anchors.fill: parent }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 12

                    RowLayout {
                        spacing: 10
                        Image {
                            width: 28
                            height: 28
                            sourceSize: Qt.size(56, 56)
                            fillMode: Image.PreserveAspectFit
                            source: {
                                var d = monitorBridge.inspectedProcess
                                var ic = d.iconName || d.name || "application-x-executable"
                                return "image://tinexus/" + ic.toLowerCase()
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: monitorBridge.inspectedProcess.name || "Process"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 15
                                font.weight: Font.Bold
                            }
                            Text {
                                text: "PID " + (monitorBridge.inspectedProcess.pid || 0) + "  ·  Parent " + (monitorBridge.inspectedProcess.ppid || 0) + "  ·  " + (monitorBridge.inspectedProcess.user || "")
                                color: rootWindow.pal.textSecondary
                                font.family: "JetBrains Mono"
                                font.pixelSize: 11
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: rootWindow.pal.borderHairline
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        rowSpacing: 8
                        columnSpacing: 16

                        Text { text: "CPU Usage"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11 }
                        Text { text: monitorBridge.inspectedProcess.cpuStr || "0.0%"; color: rootWindow.accentColor; font.family: "JetBrains Mono"; font.pixelSize: 11 }

                        Text { text: "Resident Memory"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11 }
                        Text { text: monitorBridge.inspectedProcess.rssStr || "0 KB"; color: rootWindow.pal.textPrimary; font.family: "JetBrains Mono"; font.pixelSize: 11 }

                        Text { text: "Disk Throughput"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11 }
                        Text { text: monitorBridge.inspectedProcess.diskStr || "—"; color: rootWindow.pal.textPrimary; font.family: "JetBrains Mono"; font.pixelSize: 11 }

                        Text { text: "Threads / Open FDs"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11 }
                        Text { text: (monitorBridge.inspectedProcess.threads || 1) + " threads  ·  " + (monitorBridge.inspectedProcess.openFds || "0") + " FDs"; color: rootWindow.pal.textPrimary; font.family: "JetBrains Mono"; font.pixelSize: 11 }

                        Text { text: "State / Energy Impact"; color: rootWindow.pal.textSecondary; font.family: "Inter"; font.pixelSize: 11 }
                        Text { text: (monitorBridge.inspectedProcess.state || "Sleeping") + "  ·  " + (monitorBridge.inspectedProcess.energyImpact || "Low"); color: rootWindow.pal.textPrimary; font.family: "Inter"; font.pixelSize: 11 }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 7
                        color: rootWindow.inputBg
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        clip: true

                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 8
                            Text {
                                width: parent.width
                                text: monitorBridge.inspectedProcess.cmdline || ""
                                color: rootWindow.pal.textSecondary
                                font.family: "JetBrains Mono"
                                font.pixelSize: 10
                                wrapMode: Text.WrapAnywhere
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            Layout.preferredWidth: 92
                            Layout.preferredHeight: 30
                            radius: 7
                            color: closeInspMa.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "Close"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: closeInspMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: monitorBridge.closeInspectModal()
                            }
                        }
                    }
                }
            }
        }

        // ── Safety Confirmation Modal Sheet ─────────────────────────
        Rectangle {
            id: killModal
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, rootWindow.isDark ? 0.65 : 0.35)
            opacity: monitorBridge.killModalOpen ? 1.0 : 0.0
            visible: opacity > 0.01
            z: 100
            property bool strongWarnConfirmed: false
            Connections {
                target: monitorBridge
                function onKillModalChanged() {
                    if (monitorBridge.killModalOpen) {
                        killModal.strongWarnConfirmed = false
                    }
                }
            }
            Behavior on opacity { NumberAnimation { duration: monitorBridge.killModalOpen ? 160 : 110; easing.type: monitorBridge.killModalOpen ? Easing.OutCubic : Easing.InCubic } }

            MouseArea { anchors.fill: parent; enabled: monitorBridge.killModalOpen }

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 460)
                height: monitorBridge.selectedIsProtected ? 228 : (monitorBridge.selectedRequiresWarning ? 268 : 186)
                radius: 12
                color: rootWindow.cardColor
                border.color: (monitorBridge.selectedIsProtected || monitorBridge.selectedRequiresWarning) ? rootWindow.pal.error : rootWindow.pal.borderHairline
                border.width: 1
                scale: monitorBridge.killModalOpen ? 1.0 : 0.96
                Behavior on scale { NumberAnimation { duration: monitorBridge.killModalOpen ? 160 : 110; easing.type: monitorBridge.killModalOpen ? Easing.OutCubic : Easing.InCubic } }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 12

                    RowLayout {
                        spacing: 12
                        Image {
                            width: 28
                            height: 28
                            sourceSize: Qt.size(56, 56)
                            fillMode: Image.PreserveAspectFit
                            source: monitorBridge.selectedIsProtected
                                    ? "image://tinexus/security-high-symbolic"
                                    : "image://tinexus/dialog-warning-symbolic"
                            Layout.alignment: Qt.AlignTop
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                text: monitorBridge.killModalForce ? "Force Quit Process?" : "Quit Process?"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 15
                                font.weight: Font.Bold
                            }

                            Text {
                                text: "Do you want to " + (monitorBridge.killModalForce ? "force quit" : "quit") + " \"" + monitorBridge.selectedProcessName + "\" (PID " + monitorBridge.selectedPid + ")?"
                                color: rootWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 38
                        radius: 6
                        color: Qt.rgba(rootWindow.pal.error.r, rootWindow.pal.error.g, rootWindow.pal.error.b, 0.14)
                        border.color: rootWindow.pal.error
                        border.width: 1
                        visible: monitorBridge.selectedIsProtected

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8
                            Image {
                                width: 15
                                height: 15
                                source: "image://tinexus/dialog-warning-symbolic"
                                sourceSize: Qt.size(30, 30)
                            }
                            Text {
                                text: "Protected core platform process. Termination is completely blocked."
                                color: rootWindow.pal.error
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 82
                        radius: 6
                        color: Qt.rgba(rootWindow.pal.warning.r, rootWindow.pal.warning.g, rootWindow.pal.warning.b, 0.14)
                        border.color: rootWindow.pal.warning
                        border.width: 1
                        visible: !monitorBridge.selectedIsProtected && monitorBridge.selectedRequiresWarning

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 6
                            Text {
                                Layout.fillWidth: true
                                text: "Critical desktop component (" + monitorBridge.selectedProcessName + "). Ending this process will disrupt your shell UI or close Activity Monitor."
                                color: rootWindow.pal.warning
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                            }
                            RowLayout {
                                spacing: 8
                                Rectangle {
                                    width: 15; height: 15; radius: 3
                                    color: killModal.strongWarnConfirmed ? rootWindow.pal.warning : "transparent"
                                    border.color: rootWindow.pal.warning
                                    border.width: 1.5
                                    Text {
                                        anchors.centerIn: parent
                                        visible: killModal.strongWarnConfirmed
                                        text: "✓"
                                        color: "#000000"
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: killModal.strongWarnConfirmed = !killModal.strongWarnConfirmed
                                    }
                                }
                                Text {
                                    text: "I understand and confirm terminating this critical component"
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: killModal.strongWarnConfirmed = !killModal.strongWarnConfirmed
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Item { Layout.fillWidth: true }

                        Rectangle {
                            Layout.preferredWidth: 82
                            Layout.preferredHeight: 30
                            radius: 7
                            color: cancelMa.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: "Cancel"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                            }

                            MouseArea {
                                id: cancelMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: monitorBridge.closeKillDialog()
                            }
                        }

                        Rectangle {
                            id: killExecuteBtn
                            readonly property bool canExecuteKill: !monitorBridge.selectedIsProtected && (!monitorBridge.selectedRequiresWarning || killModal.strongWarnConfirmed)
                            Layout.preferredWidth: monitorBridge.killModalForce ? 102 : 92
                            Layout.preferredHeight: 30
                            radius: 7
                            color: killExecuteBtn.canExecuteKill ? rootWindow.pal.error : rootWindow.pal.hoverFill
                            opacity: killExecuteBtn.canExecuteKill ? (actionMa.containsMouse ? 0.88 : 1.0) : 0.45

                            Text {
                                anchors.centerIn: parent
                                text: monitorBridge.selectedIsProtected ? "Blocked" : (monitorBridge.killModalForce ? "Force Quit" : "Quit")
                                color: killExecuteBtn.canExecuteKill ? "#FFFFFF" : rootWindow.pal.textDisabled
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                id: actionMa
                                anchors.fill: parent
                                enabled: killExecuteBtn.canExecuteKill
                                hoverEnabled: true
                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: monitorBridge.confirmKillProcess()
                            }
                        }
                    }
                }
            }
        }
    }
}
