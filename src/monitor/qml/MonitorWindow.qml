// ============================================================================
// MonitorWindow.qml — Modular Qt6 / QML Tinexus Activity Monitor Shell
// Uses Theme.qml tokens, tinexus-monitor-icons SVGs, StackLayout & shortcuts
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
    readonly property color trackBg: pal.bgSidebar
    readonly property color chartBg: pal.inputBg
    readonly property string chartGrid: Qt.rgba(pal.textPrimary.r, pal.textPrimary.g, pal.textPrimary.b, 0.08).toString()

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
        contextMenuVisible = false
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

    onIsDarkChanged: {
        if (activeTab === 1) {
            Qt.callLater(performanceView.repaintAllCharts)
        }
    }

    onActiveTabChanged: {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.activeTab = activeTab
        }
        if (activeTab === 1) {
            Qt.callLater(performanceView.repaintAllCharts)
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
            monitorBridge.isVisible = (rootWindow.visible && rootWindow.visibility !== Window.Minimized)
        }
    }
    onVisibilityChanged: function(visibilityArg) {
        if (typeof monitorBridge !== "undefined") {
            monitorBridge.isVisible = (rootWindow.visible && visibilityArg !== Window.Minimized)
        }
    }

    // 1500ms refresh timer; pauses cleanly when window is hidden or minimized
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
                        color: Qt.rgba(rootWindow.pal.error.r, rootWindow.pal.error.g, rootWindow.pal.error.b, 0.14)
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

                    // Clean StackLayout prevents multi-view height jumps during tab changes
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
