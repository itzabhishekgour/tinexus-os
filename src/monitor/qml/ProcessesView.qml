// ============================================================================
// ProcessesView.qml — Search, Category Pills, Tree Mode & Virtualized Process Table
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
    readonly property int colWidthPid: 54
    readonly property int colWidthUser: appWin.width < 860 ? 60 : 78
    readonly property int colWidthCpu: 60
    readonly property int colWidthMem: 68
    readonly property int colWidthDisk: 64
    readonly property int colWidthEnergy: appWin.width >= 1060 ? 74 : 0
    readonly property int colWidthState: 68
    readonly property int colSpacing: 6
    readonly property int fixedColsTotal: colWidthPid + colWidthUser + colWidthCpu + colWidthMem + colWidthDisk
                                          + (colWidthEnergy > 0 ? colWidthEnergy + colSpacing : 0)
                                          + colWidthState + colSpacing * 6
    readonly property int colWidthName: Math.max(100, procList.width - 24 - fixedColsTotal)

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
        anchors.margins: 12
        spacing: 10

        // Responsive Filter & Action Toolbar (never overflows at >= 780px)
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            // Search Box
            Rectangle {
                Layout.fillWidth: true
                Layout.minimumWidth: 110
                Layout.maximumWidth: 240
                Layout.preferredHeight: 30
                radius: 8
                color: appWin.pal.inputBg
                border.color: searchInput.activeFocus ? appWin.acc.focus_ring : appWin.pal.borderHairline
                border.width: searchInput.activeFocus ? 2 : 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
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
                            text: procRoot.compactToolbar ? "Filter..." : "Filter name or PID..."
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

            // Category Filter Pills
            Rectangle {
                Layout.preferredWidth: procRoot.compactToolbar ? 166 : 196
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

            // Process Tree Toggle Button
            Rectangle {
                Layout.preferredWidth: 30
                Layout.preferredHeight: 28
                radius: 7
                color: monitorBridge.treeMode ? appWin.acc.selected_tint : (treeMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                border.color: monitorBridge.treeMode ? appWin.accentColor : appWin.pal.borderHairline
                border.width: 1

                MonitorVectorIcon {
                    anchors.centerIn: parent
                    name: "processes"
                    size: 14
                    color: monitorBridge.treeMode ? appWin.accentColor : appWin.pal.textPrimary
                }

                ToolTip.visible: treeMa.containsMouse
                ToolTip.delay: 450
                ToolTip.text: "Toggle Process Tree Hierarchy"

                MouseArea {
                    id: treeMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: monitorBridge.treeMode = !monitorBridge.treeMode
                }
            }

            // Process Count Badge (shown cleanly when space permits)
            Text {
                visible: appWin.width >= 960
                text: monitorBridge.processCount + " Procs"
                color: appWin.pal.textSecondary
                font.pixelSize: 11
                Layout.alignment: Qt.AlignVCenter
            }

            // Inspect Button
            Rectangle {
                Layout.preferredWidth: procRoot.compactToolbar ? 30 : 76
                Layout.preferredHeight: 28
                radius: 7
                color: monitorBridge.selectedPid > 0 ? (inspectBtnMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill) : "transparent"
                border.color: appWin.pal.borderHairline
                border.width: 1
                opacity: monitorBridge.selectedPid > 0 ? 1.0 : 0.4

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

            // Quit Process Button
            Rectangle {
                readonly property bool enabledAction: monitorBridge.selectedPid > 0 && !monitorBridge.selectedIsProtected
                Layout.preferredWidth: procRoot.compactToolbar ? 30 : 64
                Layout.preferredHeight: 28
                radius: 7
                color: enabledAction ? (endMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill) : "transparent"
                border.color: appWin.pal.borderHairline
                border.width: 1
                opacity: enabledAction ? 1.0 : 0.4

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
                Layout.preferredWidth: procRoot.compactToolbar ? 30 : 88
                Layout.preferredHeight: 28
                radius: 7
                color: monitorBridge.selectedPid > 0
                       ? (forceMa.containsMouse ? appWin.pal.error : Qt.rgba(appWin.pal.error.r, appWin.pal.error.g, appWin.pal.error.b, 0.14))
                       : "transparent"
                border.color: monitorBridge.selectedPid > 0 ? appWin.pal.error : appWin.pal.borderHairline
                border.width: 1
                opacity: monitorBridge.selectedPid > 0 ? (monitorBridge.selectedIsProtected ? 0.45 : 1.0) : 0.4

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
                        text: "Force Quit"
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

        // Process Table Card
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
                spacing: 0

                // Table Header
                Rectangle {
                    Layout.fillWidth: true
                    height: 32
                    color: appWin.pal.bgSidebar

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: appWin.pal.borderHairline
                    }

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: procRoot.colSpacing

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
                                        color: monitorBridge.sortColumn === colKey ? appWin.accentColor : appWin.pal.textSecondary
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                        anchors.verticalCenter: parent.verticalCenter
                                    }

                                    MonitorVectorIcon {
                                        visible: monitorBridge.sortColumn === colKey
                                        name: monitorBridge.sortAscending ? "chevron-up" : "chevron-down"
                                        size: 10
                                        color: appWin.accentColor
                                        anchors.verticalCenter: parent.verticalCenter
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
                            width: procRoot.colWidthName; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "Process Name"; item.colKey = "name"; }
                        }
                        Loader {
                            width: procRoot.colWidthPid; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "PID"; item.colKey = "pid"; }
                        }
                        Loader {
                            width: procRoot.colWidthUser; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "User"; item.colKey = "user"; }
                        }
                        Loader {
                            width: procRoot.colWidthCpu; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "% CPU"; item.colKey = "cpu"; }
                        }
                        Loader {
                            width: procRoot.colWidthMem; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "Memory"; item.colKey = "memory"; }
                        }
                        Loader {
                            width: procRoot.colWidthDisk; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "Disk I/O"; item.colKey = "disk"; }
                        }
                        Loader {
                            visible: procRoot.colWidthEnergy > 0
                            width: procRoot.colWidthEnergy; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "Impact"; item.colKey = "cpu"; }
                        }
                        Loader {
                            width: procRoot.colWidthState; height: parent.height
                            sourceComponent: headerColComp
                            onLoaded: { item.title = "State"; item.colKey = "state"; }
                        }
                    }
                }

                // Virtualized Table Rows ListView
                ListView {
                    id: procList
                    objectName: "procList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: monitorBridge.processModel
                    boundsBehavior: Flickable.StopAtBounds

                    // Empty search state
                    Item {
                        anchors.centerIn: parent
                        width: 240
                        height: 90
                        visible: procList.count === 0

                        Column {
                            anchors.centerIn: parent
                            spacing: 6
                            MonitorVectorIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                name: "search"
                                size: 22
                                color: appWin.pal.textDisabled
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "No matching processes"
                                color: appWin.pal.textSecondary
                                font.pixelSize: 12
                            }
                        }
                    }

                    delegate: Rectangle {
                        id: procRow
                        width: procList.width
                        height: 30
                        readonly property bool isSelected: model.pid === monitorBridge.selectedPid
                        color: {
                            if (procRow.isSelected) return appWin.acc.selected_tint
                            if (rowMa.containsMouse) return appWin.pal.hoverFill
                            return index % 2 === 0 ? "transparent" : (appWin.isDark ? Qt.rgba(1, 1, 1, 0.018) : Qt.rgba(0, 0, 0, 0.02))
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
                                monitorBridge.selectProcess(model.pid)
                                if (mouse.button === Qt.RightButton) {
                                    appWin.contextPid = model.pid
                                    appWin.contextName = model.name
                                    appWin.contextCmdline = model.cmdline
                                    appWin.contextState = model.state
                                    appWin.contextProtected = model.isProtected
                                    var pt = rowMa.mapToItem(appWin.contentItem, mouse.x, mouse.y)
                                    appWin.contextMenuX = pt.x
                                    appWin.contextMenuY = pt.y
                                    appWin.contextMenuVisible = true
                                }
                            }
                            onDoubleClicked: function(mouse) {
                                if (mouse.button === Qt.LeftButton) {
                                    monitorBridge.inspectProcess(model.pid)
                                }
                            }
                        }

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: procRoot.colSpacing

                            Item {
                                width: procRoot.colWidthName
                                height: parent.height
                                clip: true

                                Row {
                                    anchors.fill: parent
                                    anchors.leftMargin: monitorBridge.treeMode ? (model.treeDepth * 12) : 0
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
                                            source: model.hasAppIcon ? ("image://tinexus/" + model.iconName.toLowerCase()) : ""
                                            visible: model.hasAppIcon && status === Image.Ready
                                        }

                                        MonitorVectorIcon {
                                            anchors.centerIn: parent
                                            size: 14
                                            visible: !procIcon.visible
                                            name: model.isProtected
                                                  ? "shield-protected"
                                                  : (model.isSystem ? "daemon" : "app-generic")
                                            color: model.isProtected
                                                   ? appWin.accentColor
                                                   : (procRow.isSelected ? appWin.pal.textPrimary : appWin.pal.textSecondary)
                                        }
                                    }

                                    Text {
                                        width: Math.max(20, parent.width - 24)
                                        text: model.name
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
                                text: model.pid
                                color: appWin.pal.textSecondary
                                font.pixelSize: 11
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Text {
                                width: procRoot.colWidthUser
                                text: model.user
                                color: appWin.pal.textSecondary
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Text {
                                width: procRoot.colWidthCpu
                                text: model.cpuStr
                                color: model.cpu >= 50.0 ? appWin.pal.error : (model.cpu >= 15.0 ? appWin.pal.warning : appWin.pal.textPrimary)
                                font.pixelSize: 11
                                font.weight: model.cpu >= 15.0 ? Font.DemiBold : Font.Normal
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Text {
                                width: procRoot.colWidthMem
                                text: model.rssStr
                                color: appWin.pal.textPrimary
                                font.pixelSize: 11
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Text {
                                width: procRoot.colWidthDisk
                                text: model.diskStr
                                color: appWin.pal.textSecondary
                                font.pixelSize: 11
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Text {
                                visible: procRoot.colWidthEnergy > 0
                                width: procRoot.colWidthEnergy
                                text: model.energyImpact
                                color: model.energyImpact === "High"
                                       ? appWin.pal.error
                                       : (model.energyImpact === "Moderate" ? appWin.pal.warning : appWin.pal.textSecondary)
                                font.pixelSize: 11
                                elide: Text.ElideRight
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Text {
                                width: procRoot.colWidthState
                                text: model.state
                                color: model.state === "Stopped" ? appWin.pal.warning : appWin.pal.textSecondary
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
}
