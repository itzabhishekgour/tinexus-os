// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// PowerConfirmationDialog.qml — System Restart, Shutdown & Graceful Close Modal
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
    readonly property string shutdownPhase: (typeof bridge !== "undefined" && bridge && bridge.shutdownPhase !== undefined) ? String(bridge.shutdownPhase) : "idle"
    readonly property string shutdownAction: (typeof bridge !== "undefined" && bridge && bridge.shutdownAction !== undefined && String(bridge.shutdownAction).length > 0) ? String(bridge.shutdownAction) : "shutdown"
    readonly property var shutdownBlockers: (typeof bridge !== "undefined" && bridge && bridge.shutdownBlockers !== undefined) ? bridge.shutdownBlockers : []
    readonly property bool isClosingPhase: shutdownPhase === "closing"
    readonly property bool isBlockedPhase: shutdownPhase === "blocked"
    readonly property bool isDialogActive: typeof bridge !== "undefined" && (bridge.powerConfirmationOpen || bridge.powerMenuOpen || isClosingPhase || isBlockedPhase)
    readonly property string liveAct: {
        if (typeof bridge === "undefined") return "shutdown";
        if (isClosingPhase || isBlockedPhase) return shutdownAction;
        if (bridge.pendingPowerAction && bridge.pendingPowerAction.length > 0) return bridge.pendingPowerAction;
        return bridge.rebootConfirmationOpen ? "reboot" : "shutdown";
    }
    readonly property bool liveIsMenu: typeof bridge !== "undefined" && bridge.powerMenuOpen && !bridge.powerConfirmationOpen && !isClosingPhase && !isBlockedPhase
    readonly property string pendingAct: isDialogActive ? liveAct : latchedAct
    readonly property bool isDesktopPowerMenu: isDialogActive ? liveIsMenu : latchedMenu
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property int blockerListHeight: Math.min(200, Math.max(52, shutdownBlockers.length * 52))
    readonly property int cardWidth: isBlockedPhase ? 460 : (isDesktopPowerMenu ? 500 : 380)
    readonly property int cardHeight: isBlockedPhase ? (174 + blockerListHeight) : (isClosingPhase ? 186 : (isDesktopPowerMenu ? 202 : 192))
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
            if (typeof bridge !== "undefined") {
                if ((root.isClosingPhase || root.isBlockedPhase) && typeof bridge.cancelPowerAction === "function") {
                    bridge.cancelPowerAction();
                } else {
                    bridge.closeAllFlyouts();
                }
            }
            event.accepted = true;
            return;
        }
        if (root.isClosingPhase) {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (typeof bridge !== "undefined" && typeof bridge.cancelPowerAction === "function") {
                    bridge.cancelPowerAction();
                }
                event.accepted = true;
            }
            return;
        }
        if (root.isBlockedPhase) {
            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right ||
                event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
                root.focusedBtn = (root.focusedBtn === 0) ? 1 : 0;
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (typeof bridge !== "undefined") {
                    if (root.focusedBtn === 1 && typeof bridge.forcePowerAction === "function") {
                        bridge.forcePowerAction();
                    } else if (typeof bridge.cancelPowerAction === "function") {
                        bridge.cancelPowerAction();
                    }
                }
                event.accepted = true;
            }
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

    readonly property bool hasCountdown: !isClosingPhase && !isBlockedPhase && (pendingAct === "shutdown" || pendingAct === "reboot" || pendingAct === "logout")
    property int countdown: 60

    function actionVerbTitle(act) {
        if (act === "reboot") return "Restart";
        if (act === "logout") return "Log Out";
        if (act === "sleep") return "Sleep";
        return "Shut Down";
    }

    function actionGerund(act) {
        if (act === "reboot") return "restarting";
        if (act === "logout") return "logging out";
        return "shutting down";
    }

    function syncLatchAndTimer() {
        if (isDialogActive) {
            const changedAct = (latchedAct !== liveAct) || (latchedMenu !== liveIsMenu);
            latchedAct = liveAct;
            latchedMenu = liveIsMenu;
            if (changedAct) root.focusedBtn = 0;
            if (!liveIsMenu && hasCountdown) {
                if (changedAct || !countdownTimer.running) {
                    root.countdown = 60;
                    countdownTimer.restart();
                }
            } else {
                countdownTimer.stop();
            }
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
            if (!root.isDialogActive || root.isDesktopPowerMenu || !root.hasCountdown) {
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
    onShutdownPhaseChanged: {
        if (isBlockedPhase || isClosingPhase) root.focusedBtn = 0;
        syncLatchAndTimer();
    }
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
            jellyOpen: root.isDialogActive
            openEdge: "center"
            elevation: 3
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "PowerConfirmationDialog"
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.jelly.spaceLg
            anchors.rightMargin: Theme.jelly.spaceLg
            anchors.topMargin: Theme.jelly.spaceLg + 6
            anchors.bottomMargin: Theme.jelly.spaceLg + 4
            spacing: Theme.jelly.spaceSm

            // Title
            Text {
                text: {
                    if (root.isClosingPhase) {
                        return "Closing Open Applications";
                    }
                    if (root.isBlockedPhase) {
                        return "Applications Are Preventing " + root.actionVerbTitle(root.pendingAct);
                    }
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
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
            }

            // Closing Phase Spinner
            Item {
                visible: root.isClosingPhase
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28

                Canvas {
                    id: closingSpinner
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.reset();
                        const cx = width / 2;
                        const cy = height / 2;
                        const r = Math.min(cx, cy) - 3;
                        ctx.lineWidth = 2.6;
                        ctx.lineCap = "round";
                        ctx.strokeStyle = root.pal.borderSubtle;
                        ctx.beginPath();
                        ctx.arc(cx, cy, r, 0, Math.PI * 2);
                        ctx.stroke();
                        ctx.strokeStyle = root.acc.primary;
                        ctx.beginPath();
                        ctx.arc(cx, cy, r, -Math.PI * 0.5, Math.PI * 0.65);
                        ctx.stroke();
                    }
                    RotationAnimator on rotation {
                        running: root.isClosingPhase
                        from: 0
                        to: 360
                        duration: 900
                        loops: Animation.Infinite
                    }
                    Connections {
                        target: root
                        function onIsDarkChanged() { closingSpinner.requestPaint(); }
                        function onAccChanged() { closingSpinner.requestPaint(); }
                    }
                }
            }

            // Message
            Text {
                text: {
                    if (root.isClosingPhase) {
                        return "Waiting for apps to save and close before " + root.actionGerund(root.pendingAct) + "...";
                    }
                    if (root.isBlockedPhase) {
                        return "Switch to an app to save your work, cancel, or force " + root.actionVerbTitle(root.pendingAct).toLowerCase() + ".";
                    }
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

            // Blocked Apps List
            Rectangle {
                visible: root.isBlockedPhase
                Layout.fillWidth: true
                Layout.preferredHeight: root.blockerListHeight
                radius: 10
                color: root.isDark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(0, 0, 0, 0.05)
                border.color: root.pal.borderSubtle
                border.width: 1
                clip: true

                ListView {
                    id: blockerList
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 4
                    clip: true
                    model: root.shutdownBlockers
                    delegate: Rectangle {
                        width: blockerList.width
                        height: 44
                        radius: 7
                        color: rowHover.hovered ? root.pal.hoverFill : "transparent"

                        HoverHandler { id: rowHover }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 10

                            Image {
                                Layout.preferredWidth: 26
                                Layout.preferredHeight: 26
                                source: {
                                    const icon = modelData.iconName ? String(modelData.iconName) : "";
                                    return icon.length > 0 ? ("image://tinexus/" + icon) : "";
                                }
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                visible: status === Image.Ready
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Text {
                                    text: modelData.appName ? String(modelData.appName) : "Application"
                                    color: root.pal.textPrimary
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: modelData.title ? String(modelData.title) : ""
                                    color: root.pal.glassTextSecondary
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                    Layout.fillWidth: true
                                }
                            }

                            Rectangle {
                                Layout.preferredHeight: 26
                                Layout.preferredWidth: switchLbl.implicitWidth + 18
                                radius: 6
                                color: switchMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                                border.color: root.pal.borderHairline
                                border.width: 1

                                Text {
                                    id: switchLbl
                                    anchors.centerIn: parent
                                    text: "Switch to App"
                                    color: root.pal.textPrimary
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                }

                                MouseArea {
                                    id: switchMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined" && typeof bridge.focusBlockerWindow === "function") {
                                            bridge.focusBlockerWindow(String(modelData.windowId));
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                visible: !root.isClosingPhase && !root.isBlockedPhase
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: root.pal.borderSubtle
            }

            Item { Layout.fillHeight: true }

            // Closing Phase Cancel Button
            RowLayout {
                visible: root.isClosingPhase
                Layout.alignment: Qt.AlignHCenter

                Rectangle {
                    Layout.preferredWidth: 110
                    Layout.preferredHeight: 30
                    radius: 8
                    color: cancelClosingMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                    border.color: root.acc.focus_ring
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: root.pal.textPrimary
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: cancelClosingMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined" && typeof bridge.cancelPowerAction === "function") {
                                bridge.cancelPowerAction();
                            }
                        }
                    }
                }
            }

            // Blocked Phase Buttons: Cancel (default) + Force <Action>
            RowLayout {
                visible: root.isBlockedPhase
                Layout.alignment: Qt.AlignHCenter
                spacing: 14

                Rectangle {
                    Layout.preferredWidth: 116
                    Layout.preferredHeight: 32
                    radius: 8
                    color: cancelBlockedMouse.containsMouse ? root.acc.hover : root.acc.primary
                    border.color: (root.focusedBtn === 0) ? root.acc.focus_ring : "transparent"
                    border.width: (root.focusedBtn === 0) ? 2 : 0

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: root.acc.btn_text
                        font.pixelSize: 13
                        font.bold: true
                    }

                    MouseArea {
                        id: cancelBlockedMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: root.focusedBtn = 0
                        onClicked: {
                            if (typeof bridge !== "undefined" && typeof bridge.cancelPowerAction === "function") {
                                bridge.cancelPowerAction();
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: forceLbl.implicitWidth + 28
                    Layout.minimumWidth: 126
                    Layout.preferredHeight: 32
                    radius: 8
                    color: forceMouse.containsMouse ? "#B91C1C" : "#DC2626"
                    border.color: (root.focusedBtn === 1) ? root.acc.focus_ring : "transparent"
                    border.width: (root.focusedBtn === 1) ? 2 : 0

                    Text {
                        id: forceLbl
                        anchors.centerIn: parent
                        text: "Force " + root.actionVerbTitle(root.pendingAct)
                        color: "#FFFFFF"
                        font.pixelSize: 13
                        font.bold: true
                    }

                    MouseArea {
                        id: forceMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: root.focusedBtn = 1
                        onClicked: {
                            if (typeof bridge !== "undefined" && typeof bridge.forcePowerAction === "function") {
                                bridge.forcePowerAction();
                            }
                        }
                    }
                }
            }

            // Desktop Alt+F4 Power Action Row (Shut Down / Restart / Log Out / Sleep / Lock)
            RowLayout {
                visible: !root.isClosingPhase && !root.isBlockedPhase && root.isDesktopPowerMenu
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
                visible: !root.isClosingPhase && !root.isBlockedPhase && root.isDesktopPowerMenu
                Layout.alignment: Qt.AlignHCenter
                Rectangle {
                    Layout.preferredWidth: 110
                    Layout.preferredHeight: 28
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
                visible: !root.isClosingPhase && !root.isBlockedPhase && !root.isDesktopPowerMenu
                Layout.alignment: Qt.AlignHCenter
                spacing: 16

                // Cancel Button
                Rectangle {
                    Layout.preferredWidth: 110
                    Layout.preferredHeight: 32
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
                        onEntered: root.focusedBtn = 0
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.closeAllFlyouts();
                            }
                        }
                    }
                }

                // Confirm Button
                Rectangle {
                    Layout.preferredWidth: 118
                    Layout.preferredHeight: 32
                    radius: 8
                    border.color: (root.focusedBtn === 1) ? root.acc.focus_ring : "transparent"
                    border.width: (root.focusedBtn === 1) ? 2 : 0
                    color: {
                        if (root.pendingAct === "shutdown") return confirmMouse.containsMouse ? "#B91C1C" : "#DC2626";
                        return confirmMouse.containsMouse ? root.acc.hover : root.acc.primary;
                    }

                    Text {
                        anchors.centerIn: parent
                        text: root.actionVerbTitle(root.pendingAct)
                        color: (root.pendingAct === "shutdown") ? "#FFFFFF" : root.acc.btn_text
                        font.pixelSize: 13
                        font.bold: true
                    }

                    MouseArea {
                        id: confirmMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: root.focusedBtn = 1
                        onClicked: root.confirmPending()
                    }
                }
            }
        }
    }
}
