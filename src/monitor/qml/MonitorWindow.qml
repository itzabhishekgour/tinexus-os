// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorWindow.qml — Modular Qt6 / QML Tinexus Activity Monitor Shell
// Matches updated dark/light Theme.qml design, tinexus-monitor-icons & WindowControls
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    width: 920
    height: 640
    minimumWidth: 780
    minimumHeight: 500
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Windowed
    title: "Activity Monitor"

    // 0: Processes, 1: Performance detail (perfSection), 2: Services
    property int activeTab: 0
    property string perfSection: "cpu" // "cpu", "memory", "disk", "network", "graphics"

    // Context Menu state
    property bool contextMenuVisible: false
    property real contextMenuX: 0
    property real contextMenuY: 0
    property int contextPid: -1
    property string contextName: ""
    property string contextCmdline: ""
    property string contextState: ""
    property bool contextProtected: false

    readonly property bool isDark: (typeof monitorBridge !== "undefined") ? monitorBridge.darkMode : true
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof monitorBridge !== "undefined") ? monitorBridge.accentIndex : 0)
    readonly property color accentColor: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color textPrimaryColor: pal.textPrimary
    readonly property color successColor: pal.success
    readonly property color warningColor: pal.warning
    readonly property color errorColor: pal.error
    readonly property color trackBg: pal.bgSidebar
    readonly property color chartBg: pal.inputBg
    readonly property color cpuSeriesColor: accentColor
    readonly property color memSeriesColor: Theme.accent(isDark, 4).primary
    readonly property color diskSeriesColor: successColor
    readonly property color netSeriesColor: Qt.rgba(
        Math.min(1.0, accentColor.r * 0.35 + successColor.r * 0.25),
        Math.min(1.0, successColor.g * 0.78 + accentColor.g * 0.22),
        Math.min(1.0, accentColor.b * 0.90 + successColor.b * 0.10),
        1.0
    )
    readonly property color gpuSeriesColor: Theme.accent(isDark, 2).primary
    readonly property string chartGrid: Qt.rgba(textPrimaryColor.r, textPrimaryColor.g, textPrimaryColor.b, 0.08).toString()

    function getHeaderTitle() {
        if (activeTab === 0) return "Processes"
        if (activeTab === 2) return "Services"
        switch (perfSection) {
            case "memory": return "Memory"
            case "disk": return "Disk"
            case "network": return "Network"
            case "graphics": return "Graphics"
            default: return "CPU"
        }
    }

    function getHeaderSubtitle() {
        if (typeof monitorBridge === "undefined") return ""
        if (activeTab === 0) {
            return monitorBridge.processCount + " shown"
        }
        if (activeTab === 2) {
            return "Managed by tinexus-serviced"
        }
        switch (perfSection) {
            case "memory": return monitorBridge.memTotalGb + " System Memory"
            case "disk": return monitorBridge.rootTotalBytes > 0 ? "Root Filesystem (/)" : "Block I/O"
            case "network": return monitorBridge.netConnected ? (monitorBridge.netActiveInterface + " · connected") : "Disconnected"
            case "graphics": return monitorBridge.gpuDeviceName
            default: return monitorBridge.cpuModel
        }
    }

    function selectTab(tab) {
        if (activeTab === tab) return
        contextMenuVisible = false
        activeTab = tab
    }

    function selectPerf(section) {
        contextMenuVisible = false
        perfSection = section
        if (activeTab !== 1) {
            activeTab = 1
        }
    }

    onActiveTabChanged: {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.activeTab = activeTab
        }
    }

    onVisibleChanged: {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.isVisible = (rootWindow.visible && rootWindow.visibility !== Window.Minimized)
        }
    }
    onVisibilityChanged: function(visibilityArg) {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.isVisible = (rootWindow.visible && visibilityArg !== Window.Minimized)
        }
    }

    // 2000ms refresh timer (at most every 2s); pauses cleanly when hidden or minimized
    Timer {
        interval: 2000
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
        focus: true

        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape) {
                if (monitorBridge.killModalOpen) {
                    monitorBridge.closeKillDialog()
                    event.accepted = true
                    return
                }
                if (monitorBridge.inspectModalOpen) {
                    monitorBridge.closeInspectModal()
                    event.accepted = true
                    return
                }
                if (rootWindow.contextMenuVisible) {
                    rootWindow.contextMenuVisible = false
                    event.accepted = true
                    return
                }
                if (processesView.searchInput.activeFocus || processesView.searchInput.text !== "") {
                    processesView.searchInput.text = ""
                    windowSurface.forceActiveFocus()
                    event.accepted = true
                    return
                }
            }

            var ctrl = (event.modifiers & Qt.ControlModifier)
            var shift = (event.modifiers & Qt.ShiftModifier)

            if (ctrl && event.key === Qt.Key_1) { rootWindow.selectTab(0); event.accepted = true; return }
            if (ctrl && event.key === Qt.Key_2) { rootWindow.selectTab(1); event.accepted = true; return }
            if (ctrl && event.key === Qt.Key_3) { rootWindow.selectTab(2); event.accepted = true; return }

            if (event.key === Qt.Key_F5 || (ctrl && event.key === Qt.Key_R)) {
                monitorBridge.refresh()
                event.accepted = true
                return
            }

            if (ctrl && event.key === Qt.Key_F) {
                rootWindow.selectTab(0)
                processesView.searchInput.forceActiveFocus()
                processesView.searchInput.selectAll()
                event.accepted = true
                return
            }

            if (rootWindow.activeTab === 0 && !monitorBridge.killModalOpen && !monitorBridge.inspectModalOpen && !processesView.searchInput.activeFocus) {
                if (event.key === Qt.Key_Up) { processesView.stepSelection(-1); event.accepted = true; return }
                if (event.key === Qt.Key_Down) { processesView.stepSelection(1); event.accepted = true; return }
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && monitorBridge.selectedPid > 0) {
                    monitorBridge.inspectProcess(monitorBridge.selectedPid)
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Delete && monitorBridge.selectedPid > 0) {
                    monitorBridge.openKillDialog(shift)
                    event.accepted = true
                    return
                }
            }
        }

        RowLayout {
            anchors.fill: parent
            spacing: 0

            MonitorSidebar {
                id: sidebarView
                appWin: rootWindow
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: rootWindow.pal.bgCanvas

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    MonitorHeader {
                        appWin: rootWindow
                    }

                    // Action Error Banner (EPERM / PID-reuse / safety rejection)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: monitorBridge.actionError !== "" ? 34 : 0
                        visible: monitorBridge.actionError !== ""
                        color: Qt.rgba(rootWindow.errorColor.r, rootWindow.errorColor.g, rootWindow.errorColor.b, 0.14)
                        border.color: rootWindow.pal.error
                        border.width: 1
                        clip: true

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 12
                            spacing: 8

                            MonitorVectorIcon {
                                name: "warning"
                                size: 14
                                color: rootWindow.pal.error
                            }

                            Text {
                                Layout.fillWidth: true
                                text: monitorBridge.actionError
                                color: rootWindow.pal.error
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

                    StackLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: rootWindow.activeTab

                        ProcessesView {
                            id: processesView
                            appWin: rootWindow
                        }

                        PerformanceView {
                            id: performanceView
                            appWin: rootWindow
                        }

                        ServicesView {
                            id: servicesView
                            appWin: rootWindow
                        }
                    }
                }
            }
        }

        MonitorContextMenu {
            appWin: rootWindow
        }

        MonitorModals {
            appWin: rootWindow
        }
    }
}
