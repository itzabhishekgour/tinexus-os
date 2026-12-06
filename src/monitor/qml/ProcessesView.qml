// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ProcessesView.qml — Borderless Process Table, Filter Toolbar & Status Footer
// Matches mon_processes_mockup; Disk I/O shown at >= 1000px; compact icons < 860px
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: procRoot
    required property var appWin

    property alias searchInput: searchInput
    property alias procList: procList

    readonly property bool compactToolbar: appWin.width < 860
    readonly property bool showDiskCol: appWin.width >= 1000
    readonly property int colWidthPid: 48
    readonly property int colWidthUser: appWin.width < 860 ? 52 : 64
    readonly property int colWidthCpu: 56
    readonly property int colWidthMem: 70
    readonly property int colWidthDisk: showDiskCol ? 74 : 0
    readonly property int colWidthState: 68
    readonly property int colSpacing: 6
    readonly property int fixedColsTotal: colWidthPid + colWidthUser + colWidthCpu + colWidthMem
                                          + (colWidthDisk > 0 ? colWidthDisk + colSpacing : 0)
                                          + colWidthState + colSpacing * 5
    readonly property int colWidthName: Math.max(96, procList.width - 28 - fixedColsTotal)

    function ensurePidVisible(pid) {
        var idx = monitorBridge.processModel.indexOfPid(pid)
        if (idx >= 0) {
            procList.positionViewAtIndex(idx, ListView.Contain)
        }
    }

    function stepSelection(delta) {
        var cnt = monitorBridge.processModel.rowCount()
        if (cnt <= 0) return
        var cur = monitorBridge.processModel.indexOfPid(monitorBridge.selectedPid)
        var next = (cur < 0) ? (delta > 0 ? 0 : cnt - 1) : Math.max(0, Math.min(cnt - 1, cur + delta))
        var pid = monitorBridge.processModel.pidAt(next)
        if (pid > 0) {
            monitorBridge.selectProcess(pid)
            procList.positionViewAtIndex(next, ListView.Contain)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Filter & Action Toolbar (collapses button labels to icons with tooltips < 860px)
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 50

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 6

                // Search Box
                Rectangle {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 110
                    Layout.preferredHeight: 30
                    radius: 8
                    color: appWin.pal.inputBg
                    border.color: searchInput.activeFocus ? appWin.acc.focus_ring : appWin.pal.borderHairline
                    border.width: searchInput.activeFocus ? 2 : 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 9
                        anchors.rightMargin: 6
                        spacing: 6

                        MonitorVectorIcon {
                            name: "search"
                            size: 13
                            color: appWin.pal.textSecondary
                            Layout.alignment: Qt.AlignVCenter
                        }

                        TextInput {
                            id: searchInput
                            objectName: "searchInput"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            color: appWin.pal.textPrimary
                            font.pixelSize: 12
                            verticalAlignment: TextInput.AlignVCenter
                            clip: true
                            selectByMouse: true

                            Text {
                                anchors.fill: parent
                                text: procRoot.compactToolbar ? "Filter..." : "Search name or PID..."
                                color: appWin.pal.textDisabled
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
                            color: clearSearchMa.containsMouse ? appWin.pal.hoverFill : "transparent"
                            visible: searchInput.text.length > 0

                            MonitorVectorIcon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 10
                                color: appWin.pal.textSecondary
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

                // Segmented Category Filter (All / Mine / System)
                Rectangle {
                    Layout.preferredWidth: procRoot.compactToolbar ? 148 : 168
                    Layout.preferredHeight: 30
                    radius: 8
                    color: appWin.trackBg
                    border.color: appWin.pal.borderHairline
                    border.width: 1

                    Row {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2

                        Repeater {
                            model: [
                                { label: "All", cat: 0 },
                                { label: "Mine", cat: 1 },
                                { label: "System", cat: 2 }
                            ]

                            Rectangle {
                                width: (parent.width - 4) / 3
                                height: parent.height
                                radius: 6
                                color: monitorBridge.category === modelData.cat ? appWin.accentColor : "transparent"

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: monitorBridge.category === modelData.cat ? appWin.accentBtnText : appWin.pal.textSecondary
                                    font.pixelSize: 11
                                    font.weight: monitorBridge.category === modelData.cat ? Font.DemiBold : Font.Normal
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

                // Tree Hierarchy Toggle Button
                Rectangle {
                    Layout.preferredWidth: 30
                    Layout.preferredHeight: 30
                    radius: 8
                    color: monitorBridge.treeMode ? appWin.acc.selected_tint : (treeMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                    border.color: monitorBridge.treeMode ? appWin.accentColor : appWin.pal.borderHairline
                    border.width: 1

                    MonitorVectorIcon {
                        anchors.centerIn: parent
                        name: "processes"
                        size: 14
                        color: monitorBridge.treeMode ? appWin.accentColor : appWin.pal.textSecondary
                    }

                    ToolTip.visible: treeMa.containsMouse
                    ToolTip.delay: 400
                    ToolTip.text: "Toggle Process Tree"

                    MouseArea {
                        id: treeMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: monitorBridge.treeMode = !monitorBridge.treeMode
                    }
                }

                // Inspect Button
                Rectangle {
                    Layout.preferredWidth: procRoot.compactToolbar ? 30 : 76
                    Layout.preferredHeight: 30
                    radius: 8
                    color: monitorBridge.selectedPid > 0 ? (inspectBtnMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill) : "transparent"
                    border.color: appWin.pal.borderHairline
                    border.width: 1
                    opacity: monitorBridge.selectedPid > 0 ? 1.0 : 0.45

                    Row {
                        anchors.centerIn: parent
                        spacing: 5
                        MonitorVectorIcon {
                            name: "inspect"
                            size: 13
                            color: appWin.pal.textPrimary
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            visible: !procRoot.compactToolbar
                            text: "Inspect"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    ToolTip.visible: inspectBtnMa.containsMouse && procRoot.compactToolbar
                    ToolTip.delay: 400
                    ToolTip.text: "Inspect Process (Enter)"

                    MouseArea {
                        id: inspectBtnMa
                        anchors.fill: parent
                        enabled: monitorBridge.selectedPid > 0
                        hoverEnabled: true
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: monitorBridge.inspectProcess(monitorBridge.selectedPid)
                    }
                }

                // Quit Button
                Rectangle {
                    readonly property bool enabledAction: monitorBridge.selectedPid > 0 && !monitorBridge.selectedIsProtected
                    Layout.preferredWidth: procRoot.compactToolbar ? 30 : 62
                    Layout.preferredHeight: 30
                    radius: 8
                    color: enabledAction ? (endMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill) : "transparent"
                    border.color: appWin.pal.borderHairline
                    border.width: 1
                    opacity: enabledAction ? 1.0 : 0.45

                    Row {
                        anchors.centerIn: parent
                        spacing: 5
                        MonitorVectorIcon {
                            name: "quit"
                            size: 13
                            color: appWin.pal.textPrimary
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            visible: !procRoot.compactToolbar
                            text: "Quit"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    ToolTip.visible: endMa.containsMouse && procRoot.compactToolbar
                    ToolTip.delay: 400
                    ToolTip.text: "Quit Process (Del)"

                    MouseArea {
                        id: endMa
                        anchors.fill: parent
                        enabled: monitorBridge.selectedPid > 0
                        hoverEnabled: true
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: monitorBridge.openKillDialog(false)
                    }
                }

                // Force Quit Button
                Rectangle {
                    objectName: "forceQuitBtn"
                    readonly property bool enabledAction: monitorBridge.selectedPid > 0 && !monitorBridge.selectedIsProtected
                    Layout.preferredWidth: procRoot.compactToolbar ? 30 : 68
                    Layout.preferredHeight: 30
                    radius: 8
                    color: monitorBridge.selectedPid > 0
                           ? (forceMa.containsMouse ? appWin.errorColor : Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.14))
                           : "transparent"
                    border.color: monitorBridge.selectedPid > 0 ? appWin.pal.error : appWin.pal.borderHairline
                    border.width: 1
                    opacity: monitorBridge.selectedPid > 0 ? (monitorBridge.selectedIsProtected ? 0.45 : 1.0) : 0.45

                    Row {
                        anchors.centerIn: parent
                        spacing: 5
                        MonitorVectorIcon {
                            name: "force-quit"
                            size: 13
                            color: (monitorBridge.selectedPid > 0 && forceMa.containsMouse) ? "#FFFFFF" : appWin.pal.error
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Text {
                            visible: !procRoot.compactToolbar
                            text: "Force"
                            color: (monitorBridge.selectedPid > 0 && forceMa.containsMouse) ? "#FFFFFF" : appWin.pal.error
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    ToolTip.visible: forceMa.containsMouse && procRoot.compactToolbar
                    ToolTip.delay: 400
                    ToolTip.text: "Force Quit (Shift+Del)"

                    MouseArea {
                        id: forceMa
                        anchors.fill: parent
                        enabled: monitorBridge.selectedPid > 0
                        hoverEnabled: true
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: monitorBridge.openKillDialog(true)
                    }
                }
            }
        }

        // Table Header Row
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            color: "transparent"

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: appWin.pal.borderHairline
            }

            Row {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: procRoot.colSpacing

                Repeater {
                    model: [
                        { title: "Name",     colKey: "name",   colWidth: procRoot.colWidthName,  alignMode: Text.AlignLeft },
                        { title: "PID",      colKey: "pid",    colWidth: procRoot.colWidthPid,   alignMode: Text.AlignRight },
                        { title: "User",     colKey: "user",   colWidth: procRoot.colWidthUser,  alignMode: Text.AlignLeft },
                        { title: "CPU",      colKey: "cpu",    colWidth: procRoot.colWidthCpu,   alignMode: Text.AlignRight },
                        { title: "Memory",   colKey: "memory", colWidth: procRoot.colWidthMem,   alignMode: Text.AlignRight },
                        { title: "Disk I/O", colKey: "disk",   colWidth: procRoot.colWidthDisk,  alignMode: Text.AlignRight },
                        { title: "State",    colKey: "state",  colWidth: procRoot.colWidthState, alignMode: Text.AlignLeft }
                    ]

                    delegate: Item {
                        id: hdrItem
                        required property var modelData
                        readonly property bool isActive: monitorBridge.sortColumn === modelData.colKey
                        visible: modelData.colWidth > 0
                        width: modelData.colWidth
                        height: 28

                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: hdrItem.modelData.alignMode === Text.AlignLeft ? parent.left : undefined
                            anchors.right: hdrItem.modelData.alignMode === Text.AlignRight ? parent.right : undefined
                            spacing: 4

                            Text {
                                text: hdrItem.modelData.title
                                color: hdrItem.isActive ? appWin.accentColor : appWin.pal.textSecondary
                                font.pixelSize: 11
                                font.weight: hdrItem.isActive ? Font.DemiBold : Font.Medium
                                elide: Text.ElideRight
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            MonitorVectorIcon {
                                visible: hdrItem.isActive
                                name: monitorBridge.sortAscending ? "chevron-up" : "chevron-down"
                                size: 9
                                color: appWin.accentColor
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: monitorBridge.toggleSort(hdrItem.modelData.colKey)
                        }
                    }
                }
            }
        }

        // Virtualized Process Table Rows
        ListView {
            id: procList
            objectName: "procList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: monitorBridge.processModel
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                width: 5
            }

            Item {
                anchors.centerIn: parent
                width: parent.width - 40
                height: 80
                visible: procList.count === 0

                Column {
                    anchors.centerIn: parent
                    spacing: 6
                    MonitorVectorIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        name: "search"
                        size: 20
                        color: appWin.pal.textDisabled
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "No matching processes found"
                        color: appWin.pal.textSecondary
                        font.pixelSize: 12
                    }
                }
            }

            delegate: Rectangle {
                id: procRow
                required property int index
                required property int pid
                required property int treeDepth
                required property string name
                required property string cmdline
                required property string iconName
                required property bool hasAppIcon
                required property string user
                required property real cpu
                required property string cpuStr
                required property string rssStr
                required property string diskStr
                required property string state
                required property bool isSystem
                required property bool isProtected

                width: procList.width
                height: 30
                readonly property bool isSelected: monitorBridge.selectedPid === procRow.pid
                color: procRow.isSelected
                       ? appWin.acc.selected_tint
                       : (rowMa.containsMouse ? appWin.pal.hoverFill : "transparent")

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: appWin.pal.borderSubtle
                }

                Rectangle {
                    visible: procRow.isSelected
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 3
                    color: appWin.accentColor
                }

                MouseArea {
                    id: rowMa
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onPressed: function(mouse) {
                        appWin.contextMenuVisible = false
                        monitorBridge.selectProcess(procRow.pid)
                        if (mouse.button === Qt.RightButton) {
                            appWin.contextPid = procRow.pid
                            appWin.contextName = procRow.name
                            appWin.contextCmdline = procRow.cmdline
                            appWin.contextState = procRow.state
                            appWin.contextProtected = procRow.isProtected
                            var pt = rowMa.mapToItem(appWin.contentItem, mouse.x, mouse.y)
                            appWin.contextMenuX = pt.x
                            appWin.contextMenuY = pt.y
                            appWin.contextMenuVisible = true
                        }
                    }
                    onDoubleClicked: function(mouse) {
                        if (mouse.button === Qt.LeftButton) {
                            monitorBridge.inspectProcess(procRow.pid)
                        }
                    }
                }

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: procRoot.colSpacing

                    Item {
                        width: procRoot.colWidthName
                        height: parent.height
                        clip: true

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: monitorBridge.treeMode ? (procRow.treeDepth * 12) : 0
                            spacing: 7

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
                                    asynchronous: false
                                    smooth: true
                                    source: procRow.hasAppIcon ? ("image://tinexus/" + procRow.iconName.toLowerCase()) : ""
                                    visible: procRow.hasAppIcon && status === Image.Ready
                                }

                                MonitorVectorIcon {
                                    anchors.centerIn: parent
                                    size: 14
                                    visible: !procIcon.visible
                                    name: procRow.isProtected
                                          ? "shield-protected"
                                          : (procRow.isSystem ? "daemon" : "app-generic")
                                    color: procRow.isProtected
                                           ? appWin.accentColor
                                           : (procRow.isSelected ? appWin.pal.textPrimary : appWin.pal.textSecondary)
                                }
                            }

                            Text {
                                width: Math.max(20, parent.width - 24)
                                text: procRow.name
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: procRow.isSelected ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }

                    Text {
                        width: procRoot.colWidthPid
                        text: procRow.pid
                        color: appWin.pal.textSecondary
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        width: procRoot.colWidthUser
                        text: procRow.user
                        color: appWin.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        width: procRoot.colWidthCpu
                        text: procRow.cpuStr
                        color: procRow.cpu >= 50.0 ? appWin.pal.error : (procRow.cpu >= 15.0 ? appWin.pal.warning : appWin.pal.textSecondary)
                        font.pixelSize: 11
                        font.weight: procRow.cpu >= 15.0 ? Font.DemiBold : Font.Normal
                        horizontalAlignment: Text.AlignRight
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        width: procRoot.colWidthMem
                        text: procRow.rssStr
                        color: appWin.pal.textPrimary
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        visible: procRoot.colWidthDisk > 0
                        width: procRoot.colWidthDisk
                        text: procRow.diskStr
                        color: appWin.pal.textSecondary
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignRight
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        width: procRoot.colWidthState
                        text: procRow.state
                        color: procRow.state === "Stopped" ? appWin.pal.warning : appWin.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }

        // Bottom Process Summary Strip
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            color: appWin.pal.bgSidebar

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: appWin.pal.borderHairline
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                text: monitorBridge.totalProcessCount + " processes" + (monitorBridge.selectedPid > 0 ? (" · 1 selected: " + monitorBridge.selectedProcessName + " (PID " + monitorBridge.selectedPid + ")") : "")
                color: appWin.pal.textSecondary
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
    }
}
