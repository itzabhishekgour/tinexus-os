// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// PowerConfirmationDialog.qml — System Restart & Shutdown Confirmation Modal
// Ref: Design Doc §14.2
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 120
    property string latchedAct: "shutdown"
    property bool latchedMenu: false
    readonly property bool isDialogActive: typeof bridge !== "undefined" && (bridge.powerConfirmationOpen || bridge.powerMenuOpen)
    readonly property string liveAct: {
        if (typeof bridge === "undefined") return "shutdown";
        if (bridge.pendingPowerAction && bridge.pendingPowerAction.length > 0) return bridge.pendingPowerAction;
        return bridge.rebootConfirmationOpen ? "reboot" : "shutdown";
    }
    readonly property bool liveIsMenu: typeof bridge !== "undefined" && bridge.powerMenuOpen && !bridge.powerConfirmationOpen
    readonly property string pendingAct: isDialogActive ? liveAct : latchedAct
    readonly property bool isDesktopPowerMenu: isDialogActive ? liveIsMenu : latchedMenu
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property int cardWidth: isDesktopPowerMenu ? 500 : 380
    readonly property int cardHeight: isDesktopPowerMenu ? 196 : 186
    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    property int focusedBtn: 0
    readonly property var menuActions: [
        { label: "Shut Down", color: "#DC2626", hover: "#B91C1C", textCol: "#FFFFFF", act: "shutdown" },
        { label: "Restart",   color: root.acc.primary, hover: root.acc.hover, textCol: root.acc.btn_text, act: "reboot" },
        { label: "Log Out",   color: root.isDark ? "#3F3D38" : "#E5E2DB", hover: root.isDark ? "#524F48" : "#D4D0C7", textCol: root.pal.textPrimary, act: "logout" },
        { label: "Sleep",     color: "#7C3AED", hover: "#6D28D9", textCol: "#FFFFFF", act: "sleep" },
        { label: "Lock",      color: root.isDark ? "#33312D" : "#E5E2DB", hover: root.isDark ? "#46433E" : "#D4D0C7", textCol: root.pal.textPrimary, act: "lock" }
    ]

    function triggerMenuAction(act) {
        if (typeof bridge === "undefined") return;
        if (act === "shutdown") bridge.requestShutdown();
        else if (act === "reboot") bridge.requestReboot();
        else if (act === "logout") bridge.requestLogout();
        else if (act === "sleep") bridge.requestSleep();
        else if (act === "lock") bridge.powerLock();
    }

    focus: isDialogActive
    Keys.onPressed: function(event) {
        if (!root.isDialogActive) return;
        if (event.key === Qt.Key_Escape) {
            if (typeof bridge !== "undefined") bridge.closeAllFlyouts();
            event.accepted = true;
            return;
        }
        if (root.isDesktopPowerMenu) {
            const total = root.menuActions.length + 1; // +1 for Cancel
            if (event.key === Qt.Key_Right || event.key === Qt.Key_Tab) {
                root.focusedBtn = (root.focusedBtn + 1) % total;
                event.accepted = true;
            } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Backtab) {
                root.focusedBtn = (root.focusedBtn + total - 1) % total;
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (root.focusedBtn < root.menuActions.length) {
                    root.triggerMenuAction(root.menuActions[root.focusedBtn].act);
                } else if (typeof bridge !== "undefined") {
                    bridge.closeAllFlyouts();
                }
                event.accepted = true;
            }
        } else {
            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right ||
                event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
                root.focusedBtn = (root.focusedBtn === 0) ? 1 : 0;
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (root.focusedBtn === 1) root.confirmPending();
                else if (typeof bridge !== "undefined") bridge.closeAllFlyouts();
                event.accepted = true;
            }
        }
    }

    readonly property bool hasCountdown: pendingAct === "shutdown" || pendingAct === "reboot" || pendingAct === "logout"
    property int countdown: 60

    function syncLatchAndTimer() {
        if (isDialogActive) {
            const changedAct = (latchedAct !== liveAct) || (latchedMenu !== liveIsMenu);
            latchedAct = liveAct;
            latchedMenu = liveIsMenu;
            if (!liveIsMenu && hasCountdown) {
                if (changedAct || !countdownTimer.running) {
                    root.countdown = 60;
                    root.focusedBtn = 0; // default Cancel for safety
                    countdownTimer.restart();
                }
            } else {
                root.focusedBtn = 0;
                countdownTimer.stop();
            }
            Qt.callLater(function() { if (root.isDialogActive) root.forceActiveFocus(); });
        } else {
            countdownTimer.stop();
        }
    }

    function confirmPending() {
        if (typeof bridge === "undefined" || !bridge.powerConfirmationOpen) return;
        countdownTimer.stop();
        if (pendingAct === "reboot") bridge.powerReboot();
        else if (pendingAct === "logout") bridge.powerLogout();
        else if (pendingAct === "sleep") bridge.powerSleep();
        else bridge.powerShutdown();
    }

    Timer {
        id: countdownTimer
        interval: 1000
        repeat: true
        running: root.isDialogActive && !root.isDesktopPowerMenu && root.hasCountdown
        onTriggered: {
            if (!root.isDialogActive || root.isDesktopPowerMenu) {
                countdownTimer.stop();
                return;
            }
            if (root.countdown > 1) {
                root.countdown -= 1;
            } else {
                countdownTimer.stop();
                root.confirmPending();
            }
        }
    }

    onIsDialogActiveChanged: syncLatchAndTimer()
    onLiveActChanged: syncLatchAndTimer()
    onLiveIsMenuChanged: syncLatchAndTimer()
    Component.onCompleted: syncLatchAndTimer()

    Item {
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        transform: Translate {
            y: dlgGlass.openOffsetY
        }

        JellyFluid {
            id: dlgGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            useModalOpacity: true
            jellyEnabled: true
            jellyOpen: typeof bridge !== "undefined" && bridge && (bridge.powerConfirmationOpen || bridge.powerMenuOpen)
            openEdge: "center"
            elevation: 3
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "PowerConfirmationDialog"
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.jelly.spaceLg
            spacing: Theme.jelly.spaceSm

        // Title
        Text {
            text: {
                if (root.isDesktopPowerMenu) return "Power Options";
                if (root.pendingAct === "reboot") return "Restart Computer";
                if (root.pendingAct === "logout") return "Log Out of Tinexus";
                if (root.pendingAct === "sleep") return "Put Computer to Sleep";
                return "Shut Down Computer";
            }
            color: root.pal.textPrimary
            font.pixelSize: 16
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }

        // Message
        Text {
            text: {
                if (root.isDesktopPowerMenu) return "Choose an action for your Tinexus session:";
                if (root.pendingAct === "reboot") {
                    return "Are you sure you want to restart now?\nSystem will automatically restart in " + root.countdown + " seconds.";
                }
                if (root.pendingAct === "logout") {
                    return "Unsaved work in open applications may be lost.\nSession will automatically log out in " + root.countdown + " seconds.";
                }
                if (root.pendingAct === "sleep") {
                    return "Are you sure you want to put this computer to sleep now?";
                }
                return "Are you sure you want to shut down now?\nSystem will automatically power off in " + root.countdown + " seconds.";
            }
            color: root.pal.glassTextSecondary
            font.pixelSize: 12
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            Layout.alignment: Qt.AlignHCenter
        }

        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: root.pal.borderSubtle
        }

        Item { Layout.fillHeight: true }

        // Desktop Alt+F4 Power Action Row (Shut Down / Restart / Log Out / Sleep / Lock)
        RowLayout {
            visible: root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            spacing: 8

            Repeater {
                model: root.menuActions
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    Layout.preferredWidth: 84
                    Layout.preferredHeight: 32
                    radius: 8
                    color: pBtnMouse.containsMouse ? modelData.hover : modelData.color
                    border.color: (root.focusedBtn === index) ? root.acc.focus_ring : root.pal.borderSubtle
                    border.width: (root.focusedBtn === index) ? 2 : 1

                    Text {
                        anchors.centerIn: parent
                        text: modelData.label
                        color: modelData.textCol
                        font.pixelSize: 12
                        font.bold: true
                    }

                    MouseArea {
                        id: pBtnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: root.focusedBtn = index
                        onClicked: root.triggerMenuAction(modelData.act)
                    }
                }
            }
        }

        RowLayout {
            visible: root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            Rectangle {
                width: 110
                height: 28
                radius: 7
                color: cancelDesktopMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                border.color: (root.focusedBtn === root.menuActions.length) ? root.acc.focus_ring : root.pal.borderHairline
                border.width: (root.focusedBtn === root.menuActions.length) ? 2 : 1
                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: root.pal.textPrimary
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                MouseArea {
                    id: cancelDesktopMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: root.focusedBtn = root.menuActions.length
                    onClicked: if (typeof bridge !== "undefined") bridge.closeAllFlyouts()
                }
            }
        }

        // Single-action Confirmation Buttons
        RowLayout {
            visible: !root.isDesktopPowerMenu
            Layout.alignment: Qt.AlignHCenter
            spacing: 16

            // Cancel Button
            Rectangle {
                width: 110
                height: 32
                radius: 8
                color: cancelMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                border.color: (root.focusedBtn === 0) ? root.acc.focus_ring : root.pal.borderHairline
                border.width: (root.focusedBtn === 0) ? 2 : 1

                Text {
                    anchors.centerIn: parent
                    text: "Cancel"
                    color: root.pal.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }

                MouseArea {
                    id: cancelMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.closeAllFlyouts();
                        }
                    }
                }
            }

            // Confirm Button
            Rectangle {
                width: 118
                height: 32
                radius: 8
                border.color: (root.focusedBtn === 1) ? root.acc.focus_ring : "transparent"
                border.width: (root.focusedBtn === 1) ? 2 : 0
                color: {
                    if (root.pendingAct === "shutdown") return confirmMouse.containsMouse ? "#B91C1C" : "#DC2626";
                    return confirmMouse.containsMouse ? root.acc.hover : root.acc.primary;
                }

                Text {
                    anchors.centerIn: parent
                    text: {
                        if (root.pendingAct === "reboot") return "Restart";
                        if (root.pendingAct === "logout") return "Log Out";
                        if (root.pendingAct === "sleep") return "Sleep";
                        return "Shut Down";
                    }
                    color: (root.pendingAct === "shutdown") ? "#FFFFFF" : root.acc.btn_text
                    font.pixelSize: 13
                    font.bold: true
                }

                MouseArea {
                    id: confirmMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.confirmPending()
                }
            }
        }
        }
    }
}
