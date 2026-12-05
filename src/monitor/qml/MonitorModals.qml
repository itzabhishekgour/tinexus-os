// ============================================================================
// MonitorModals.qml — Responsive Inspect & Safety Confirmation Modals
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: modalsRoot
    required property var appWin
    anchors.fill: parent
    z: 90

    // ── 1. Process Inspect Modal ──────────────────────────────────
    Rectangle {
        id: inspectModal
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, appWin.isDark ? 0.60 : 0.35)
        visible: monitorBridge.inspectModalOpen
        z: 90

        MouseArea {
            anchors.fill: parent
            enabled: monitorBridge.inspectModalOpen
            onClicked: monitorBridge.closeInspectModal()
        }

        Rectangle {
            objectName: "inspectDialog"
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 490)
            height: Math.min(parent.height - 32, 370)
            radius: 12
            color: appWin.pal.bgCard
            border.color: appWin.pal.borderHairline
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                RowLayout {
                    spacing: 10

                    Item {
                        width: 28
                        height: 28
                        Layout.alignment: Qt.AlignVCenter

                        Image {
                            id: inspAppIcon
                            anchors.fill: parent
                            sourceSize.width: 48
                            sourceSize.height: 48
                            fillMode: Image.PreserveAspectFit
                            source: {
                                var d = monitorBridge.inspectedProcess
                                return (d.hasAppIcon && d.iconName) ? ("image://tinexus/" + d.iconName.toLowerCase()) : ""
                            }
                            visible: Boolean(monitorBridge.inspectedProcess.hasAppIcon) && status === Image.Ready
                        }

                        MonitorVectorIcon {
                            anchors.centerIn: parent
                            size: 24
                            visible: !inspAppIcon.visible
                            name: monitorBridge.inspectedProcess.isProtected
                                  ? "shield-protected"
                                  : (monitorBridge.inspectedProcess.isSystem ? "daemon" : "app-generic")
                            color: monitorBridge.inspectedProcess.isProtected ? appWin.accentColor : appWin.pal.textPrimary
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: monitorBridge.inspectedProcess.name || "Process"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 15
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Text {
                            text: "PID " + (monitorBridge.inspectedProcess.pid || 0) + "  ·  Parent " + (monitorBridge.inspectedProcess.ppid || 0) + "  ·  " + (monitorBridge.inspectedProcess.user || "")
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: appWin.pal.borderHairline
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    rowSpacing: 7
                    columnSpacing: 16

                    Text { text: "CPU Usage"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: monitorBridge.inspectedProcess.cpuStr || "0.0%"; color: appWin.accentColor; font.pixelSize: 11 }

                    Text { text: "Resident Memory"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: monitorBridge.inspectedProcess.rssStr || "0 KB"; color: appWin.pal.textPrimary; font.pixelSize: 11 }

                    Text { text: "Disk Throughput"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: monitorBridge.inspectedProcess.diskStr || "—"; color: appWin.pal.textPrimary; font.pixelSize: 11 }

                    Text { text: "Threads / Open FDs"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: (monitorBridge.inspectedProcess.threads || 1) + " threads  ·  " + (monitorBridge.inspectedProcess.openFds || "0") + " FDs"; color: appWin.pal.textPrimary; font.pixelSize: 11 }

                    Text { text: "State / Energy Impact"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: (monitorBridge.inspectedProcess.state || "Sleeping") + "  ·  " + (monitorBridge.inspectedProcess.energyImpact || "Low"); color: appWin.pal.textPrimary; font.pixelSize: 11 }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 7
                    color: appWin.pal.inputBg
                    border.color: appWin.pal.borderHairline
                    border.width: 1
                    clip: true

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 8
                        Text {
                            width: parent.width
                            text: monitorBridge.inspectedProcess.cmdline || ""
                            color: appWin.pal.textSecondary
                            font.pixelSize: 10
                            wrapMode: Text.WrapAnywhere
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: copyCmdRow.implicitWidth + 16
                        Layout.preferredHeight: 30
                        radius: 7
                        color: copyCmdMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill
                        border.color: appWin.pal.borderHairline
                        border.width: 1
                        Row {
                            id: copyCmdRow
                            anchors.centerIn: parent
                            spacing: 6
                            MonitorVectorIcon { name: "copy"; size: 12; color: appWin.pal.textPrimary; anchors.verticalCenter: parent.verticalCenter }
                            Text { text: "Copy Command"; color: appWin.pal.textPrimary; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
                        }
                        MouseArea {
                            id: copyCmdMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: monitorBridge.copyText(monitorBridge.inspectedProcess.cmdline || "")
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        Layout.preferredWidth: 88
                        Layout.preferredHeight: 30
                        radius: 7
                        color: closeInspMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill
                        border.color: appWin.pal.borderHairline
                        border.width: 1
                        Text {
                            anchors.centerIn: parent
                            text: "Close"
                            color: appWin.pal.textPrimary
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

    // ── 2. Safety Confirmation Modal Sheet ─────────────────────────
    Rectangle {
        id: killModal
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, appWin.isDark ? 0.65 : 0.35)
        visible: monitorBridge.killModalOpen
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

        MouseArea { anchors.fill: parent; enabled: monitorBridge.killModalOpen }

        Rectangle {
            objectName: "killDialog"
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 460)
            height: Math.min(parent.height - 32, killModalCol.implicitHeight + 38)
            radius: 12
            color: appWin.pal.bgCard
            border.color: (monitorBridge.selectedIsProtected || monitorBridge.selectedRequiresWarning) ? appWin.pal.error : appWin.pal.borderHairline
            border.width: 1

            ColumnLayout {
                id: killModalCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 19
                spacing: 12

                RowLayout {
                    spacing: 12
                    MonitorVectorIcon {
                        name: monitorBridge.selectedIsProtected ? "shield-protected" : "warning"
                        size: 26
                        color: monitorBridge.selectedIsProtected ? appWin.pal.error : appWin.pal.warning
                        Layout.alignment: Qt.AlignTop
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: monitorBridge.killModalForce ? "Force Quit Process?" : "Quit Process?"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 15
                            font.weight: Font.Bold
                        }

                        Text {
                            text: "Do you want to " + (monitorBridge.killModalForce ? "force quit" : "quit") + " \"" + monitorBridge.selectedProcessName + "\" (PID " + monitorBridge.selectedPid + ")?"
                            color: appWin.pal.textSecondary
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
                    color: Qt.rgba(appWin.pal.error.r, appWin.pal.error.g, appWin.pal.error.b, 0.14)
                    border.color: appWin.pal.error
                    border.width: 1
                    visible: monitorBridge.selectedIsProtected

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8
                        MonitorVectorIcon {
                            name: "warning"
                            size: 15
                            color: appWin.pal.error
                        }
                        Text {
                            text: "Protected core platform process. Termination is completely blocked."
                            color: appWin.pal.error
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: warnInnerCol.implicitHeight + 18
                    radius: 6
                    color: Qt.rgba(appWin.pal.warning.r, appWin.pal.warning.g, appWin.pal.warning.b, 0.14)
                    border.color: appWin.pal.warning
                    border.width: 1
                    visible: !monitorBridge.selectedIsProtected && monitorBridge.selectedRequiresWarning

                    ColumnLayout {
                        id: warnInnerCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 9
                        spacing: 7

                        Text {
                            Layout.fillWidth: true
                            text: "Critical desktop component (" + monitorBridge.selectedProcessName + "). Ending this process will disrupt your shell UI or close Activity Monitor."
                            color: appWin.pal.warning
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            wrapMode: Text.Wrap
                        }

                        RowLayout {
                            spacing: 8
                            Rectangle {
                                width: 15
                                height: 15
                                radius: 3
                                color: killModal.strongWarnConfirmed ? appWin.pal.warning : "transparent"
                                border.color: appWin.pal.warning
                                border.width: 1.5
                                Text {
                                    anchors.centerIn: parent
                                    visible: killModal.strongWarnConfirmed
                                    text: "✓"
                                    color: appWin.accentBtnText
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
                                color: appWin.pal.textPrimary
                                font.pixelSize: 11
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: killModal.strongWarnConfirmed = !killModal.strongWarnConfirmed
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        Layout.preferredWidth: 82
                        Layout.preferredHeight: 30
                        radius: 7
                        color: cancelMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill
                        border.color: appWin.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: appWin.pal.textPrimary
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
                        color: killExecuteBtn.canExecuteKill ? appWin.pal.error : appWin.pal.hoverFill
                        opacity: killExecuteBtn.canExecuteKill ? (actionMa.containsMouse ? 0.88 : 1.0) : 0.45

                        Text {
                            anchors.centerIn: parent
                            text: monitorBridge.selectedIsProtected ? "Blocked" : (monitorBridge.killModalForce ? "Force Quit" : "Quit")
                            color: killExecuteBtn.canExecuteKill ? "#FFFFFF" : appWin.pal.textDisabled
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
