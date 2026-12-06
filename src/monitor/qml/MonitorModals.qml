// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorModals.qml — Inspect Modal & Safety Confirmation / Blocked Dialogs
// Matches mon_blocked_mockup & mon_warning_mockup with component-specific copy
// ============================================================================
import QtQuick
import QtQuick.Layouts

Item {
    id: modalsRoot
    required property var appWin
    anchors.fill: parent
    z: 90

    function blockedReasonText(procName, pid) {
        if (pid <= 1 || procName === "systemd" || procName === "init") {
            return "The system depends on this process. Ending it would stop the whole computer, so Activity Monitor does not allow it."
        }
        if (procName === "tinexus-comp") {
            return "The graphical session runs inside this Wayland compositor. Ending it would close every open window immediately, so Activity Monitor does not allow it."
        }
        if (procName === "tinexus-serviced") {
            return "Core desktop daemons depend on this supervisor. Ending it would destabilize the platform, so Activity Monitor does not allow it."
        }
        if (procName === "tinexus-session") {
            return "Your active desktop session depends on this manager. Ending it would log you out immediately, so Activity Monitor does not allow it."
        }
        if (procName === "tinexus-lock") {
            return "This lock daemon protects your desktop authentication boundary, so Activity Monitor does not allow ending it."
        }
        if (procName.indexOf("dbus") !== -1) {
            return "System and desktop services communicate over this message bus. Ending it would freeze the desktop, so Activity Monitor does not allow it."
        }
        return "The system depends on this core process. Ending it is not allowed by Activity Monitor."
    }

    function warningReasonText(procName) {
        if (procName === "tinexus-shell") {
            return "The top bar and overview will disappear until the shell starts again. Unsaved changes in this process will be lost."
        }
        if (procName === "tinexus-dock") {
            return "The application dock will disappear until it starts again. Any open previews or state in the dock will reset."
        }
        if (procName === "tinexus-desktop") {
            return "Desktop icons and desktop file interactions will disappear until the desktop surface starts again."
        }
        if (procName === "tinexus-polkit-agent") {
            return "System privilege prompts will stop appearing until the Polkit agent restarts."
        }
        if (procName === "tinexus-monitor") {
            return "Activity Monitor will close immediately and discard its live telemetry history."
        }
        return "Ending this desktop component may disrupt active desktop UI until it starts again. Unsaved changes in this process will be lost."
    }

    // ── 1. Inspect Process Details Modal Sheet ─────────────────────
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
                        Image {
                            id: inspAppIcon
                            anchors.fill: parent
                            source: monitorBridge.inspectedProcess.hasAppIcon
                                    ? ("image://tinexus/" + String(monitorBridge.inspectedProcess.iconName || "").toLowerCase())
                                    : ""
                            visible: Boolean(monitorBridge.inspectedProcess.hasAppIcon) && status === Image.Ready
                        }
                        MonitorVectorIcon {
                            anchors.centerIn: parent
                            size: 20
                            visible: !inspAppIcon.visible
                            name: monitorBridge.inspectedProcess.isProtected ? "shield-protected" : "inspect"
                            color: appWin.accentColor
                        }
                    }

                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: monitorBridge.inspectedProcess.name || "Process Details"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 15
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                            width: parent.width
                        }
                        Text {
                            text: "PID " + (monitorBridge.inspectedProcess.pid || 0)
                                  + " · Parent " + (monitorBridge.inspectedProcess.ppid || 0)
                                  + " · " + (monitorBridge.inspectedProcess.user || "")
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: appWin.pal.borderSubtle }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 6

                    Text { text: "CPU Usage"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: monitorBridge.inspectedProcess.cpuStr || "0.0%"; color: appWin.accentColor; font.pixelSize: 11; font.weight: Font.DemiBold }

                    Text { text: "Resident Memory"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text { text: monitorBridge.inspectedProcess.rssStr || "0 MB"; color: appWin.pal.textPrimary; font.pixelSize: 11; font.weight: Font.DemiBold }

                    Text { text: "Disk Throughput"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text {
                        text: "R: " + (monitorBridge.inspectedProcess.diskRead || "0 KB/s")
                              + "  W: " + (monitorBridge.inspectedProcess.diskWrite || "0 KB/s")
                        color: appWin.pal.textPrimary
                        font.pixelSize: 11
                    }

                    Text { text: "Threads / Open FDs"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text {
                        text: (monitorBridge.inspectedProcess.threads || 1) + " threads · "
                              + (monitorBridge.inspectedProcess.openFds || 0) + " FDs"
                        color: appWin.pal.textPrimary
                        font.pixelSize: 11
                    }

                    Text { text: "State / Energy Impact"; color: appWin.pal.textSecondary; font.pixelSize: 11 }
                    Text {
                        text: (monitorBridge.inspectedProcess.state || "") + " · "
                              + (monitorBridge.inspectedProcess.energyImpact || "Low")
                        color: appWin.pal.textPrimary
                        font.pixelSize: 11
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 8
                    color: appWin.pal.inputBg
                    border.color: appWin.pal.borderHairline
                    border.width: 1

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 10
                        contentWidth: width
                        contentHeight: cmdText.implicitHeight
                        clip: true

                        Text {
                            id: cmdText
                            width: parent.width
                            text: monitorBridge.inspectedProcess.cmdline || ""
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            wrapMode: Text.WrapAnywhere
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: copyCmdRow.implicitWidth + 20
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
                        Layout.preferredWidth: 84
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
                            font.weight: Font.Medium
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

    // ── 2. Safety Confirmation / Blocked Dialogs ───────────────────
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
            width: Math.min(parent.width - 32, 430)
            height: Math.min(parent.height - 32, killModalCol.implicitHeight + 40)
            radius: 12
            color: appWin.pal.bgCard
            border.color: appWin.pal.borderHairline
            border.width: 1

            ColumnLayout {
                id: killModalCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 14

                // Header Row (Shield for Blocked, Warning triangle for Strong Warning / Quit)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    MonitorVectorIcon {
                        name: monitorBridge.selectedIsProtected ? "shield-protected" : "warning"
                        size: 24
                        color: monitorBridge.selectedIsProtected ? appWin.accentColor : appWin.pal.warning
                        Layout.alignment: Qt.AlignTop
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: monitorBridge.selectedIsProtected
                                  ? ("\"" + monitorBridge.selectedProcessName + "\" can't be quit")
                                  : ((monitorBridge.killModalForce ? "Force quit \"" : "Quit \"") + monitorBridge.selectedProcessName + "\"?")
                            color: appWin.pal.textPrimary
                            font.pixelSize: 15
                            font.weight: Font.Bold
                            wrapMode: Text.Wrap
                        }

                        Text {
                            text: "PID " + monitorBridge.selectedPid
                            color: appWin.pal.textSecondary
                            font.pixelSize: 12
                        }
                    }
                }

                // Body Copy
                Text {
                    Layout.fillWidth: true
                    text: monitorBridge.selectedIsProtected
                          ? modalsRoot.blockedReasonText(monitorBridge.selectedProcessName, monitorBridge.selectedPid)
                          : (monitorBridge.selectedRequiresWarning
                             ? modalsRoot.warningReasonText(monitorBridge.selectedProcessName)
                             : "Unsaved changes in this process will be lost.")
                    color: appWin.pal.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    lineHeight: 1.35
                }

                // Confirmation Checkbox (ONLY shown for StrongWarning targets)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 9
                    visible: !monitorBridge.selectedIsProtected && monitorBridge.selectedRequiresWarning

                    Rectangle {
                        width: 16
                        height: 16
                        radius: 4
                        color: killModal.strongWarnConfirmed ? appWin.pal.warning : "transparent"
                        border.color: killModal.strongWarnConfirmed ? appWin.pal.warning : appWin.pal.textSecondary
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
                        text: monitorBridge.killModalForce
                              ? "I understand, force quit it anyway"
                              : "I understand, quit it anyway"
                        color: appWin.pal.textPrimary
                        font.pixelSize: 12
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: killModal.strongWarnConfirmed = !killModal.strongWarnConfirmed
                        }
                    }
                }

                // Action Buttons Row: Blocked -> ONLY OK; Warning/Normal -> Cancel + Force Quit / Quit
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Item { Layout.fillWidth: true }

                    // Blocked -> single primary OK button
                    Rectangle {
                        visible: monitorBridge.selectedIsProtected
                        Layout.preferredWidth: 72
                        Layout.preferredHeight: 32
                        radius: 7
                        color: okMa.pressed ? appWin.acc.pressed : (okMa.containsMouse ? appWin.acc.hover : appWin.accentColor)

                        Text {
                            anchors.centerIn: parent
                            text: "OK"
                            color: appWin.accentBtnText
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: okMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: monitorBridge.closeKillDialog()
                        }
                    }

                    // Non-blocked -> Cancel button
                    Rectangle {
                        visible: !monitorBridge.selectedIsProtected
                        Layout.preferredWidth: 82
                        Layout.preferredHeight: 32
                        radius: 7
                        color: cancelMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill
                        border.color: appWin.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: appWin.pal.textPrimary
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }

                        MouseArea {
                            id: cancelMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: monitorBridge.closeKillDialog()
                        }
                    }

                    // Non-blocked -> Quit / Force Quit button (enabled only after checkbox when StrongWarning)
                    Rectangle {
                        id: killExecuteBtn
                        visible: !monitorBridge.selectedIsProtected
                        readonly property bool canExecuteKill: !monitorBridge.selectedRequiresWarning || killModal.strongWarnConfirmed
                        Layout.preferredWidth: monitorBridge.killModalForce ? 100 : 82
                        Layout.preferredHeight: 32
                        radius: 7
                        color: killExecuteBtn.canExecuteKill ? appWin.pal.error : appWin.pal.hoverFill
                        border.color: killExecuteBtn.canExecuteKill ? appWin.errorColor : Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.35)
                        border.width: 1
                        opacity: killExecuteBtn.canExecuteKill ? (actionMa.containsMouse ? 0.88 : 1.0) : 0.45

                        Text {
                            anchors.centerIn: parent
                            text: monitorBridge.killModalForce ? "Force Quit" : "Quit"
                            color: killExecuteBtn.canExecuteKill ? "#FFFFFF" : appWin.pal.error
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
