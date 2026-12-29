// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// LockWindow.qml — Qt6 / QML Lock Screen with JellyFluid & PAM Integration
// Ref: Design Doc §6.1 (60px blur, 80% saturation, 70% brightness)
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    width: Screen.width > 0 ? Screen.width : 1920
    height: Screen.height > 0 ? Screen.height : 1080
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    property bool showPassword: false
    property string confirmAction: "" // "" | "logout" | "reboot" | "shutdown"

    function executeConfirmedPowerAction() {
        var act = confirmAction;
        confirmAction = "";
        if (typeof bridge === "undefined") return;
        if (act === "logout") bridge.logOut();
        else if (act === "reboot") bridge.reboot();
        else if (act === "shutdown") bridge.powerOff();
    }

    Component.onCompleted: {
        passwordField.forceActiveFocus();
        lockEntryAnim.start();
    }

    // ── Root Item for Global Focus and Key Handling ─────────────
    Item {
        id: rootItem
        anchors.fill: parent
        focus: true
        opacity: 0.0

        Keys.onEscapePressed: (event) => {
            if (rootWindow.confirmAction.length > 0) {
                rootWindow.confirmAction = "";
                passwordField.forceActiveFocus();
            } else if (typeof bridge !== "undefined" && bridge.switchUserMode) {
                bridge.cancelSwitchUser();
                passwordField.forceActiveFocus();
            } else {
                passwordField.text = "";
                rootWindow.showPassword = false;
            }
            event.accepted = true;
        }

        Keys.onReturnPressed: (event) => {
            if (rootWindow.confirmAction.length > 0) {
                rootWindow.executeConfirmedPowerAction();
                event.accepted = true;
                return;
            }
            if (typeof bridge !== "undefined") {
                bridge.authenticate(passwordField.text);
            }
            event.accepted = true;
        }

        Keys.onEnterPressed: (event) => {
            if (rootWindow.confirmAction.length > 0) {
                rootWindow.executeConfirmedPowerAction();
                event.accepted = true;
                return;
            }
            if (typeof bridge !== "undefined") {
                bridge.authenticate(passwordField.text);
            }
            event.accepted = true;
        }

        // ── Solid Canvas Fallback Behind Wallpaper/Glass ────────────
        Rectangle {
            anchors.fill: parent
            z: -2
            color: rootWindow.pal.bgCanvas
            opacity: lockWallpaper.status === Image.Ready ? 0.0 : 1.0
        }

        // ── Full-Screen Wallpaper Backdrop (Dynamic Dark/Light Synced) ──
        Image {
            id: lockWallpaper
            anchors.fill: parent
            z: -1
            source: (typeof bridge !== "undefined" && bridge.wallpaperPath)
                    ? ("file://" + bridge.wallpaperPath)
                    : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: true
            opacity: status === Image.Ready ? 1.0 : 0.0
            Behavior on opacity {
                NumberAnimation { duration: 250; easing.type: Easing.InOutCubic }
            }
        }

        // ── Full-Screen Plain Blur Scrim (no stacked JellyFluid) ────
        Rectangle {
            id: bgGlass
            anchors.fill: parent
            color: rootWindow.isDark
                ? Qt.rgba(26 / 255.0, 25 / 255.0, 23 / 255.0, lockWallpaper.status === Image.Ready ? 0.44 : 0.72)
                : Qt.rgba(244 / 255.0, 243 / 255.0, 239 / 255.0, lockWallpaper.status === Image.Ready ? 0.36 : 0.78)
        }

        // Clicking anywhere on screen refocuses the password input
        MouseArea {
            anchors.fill: parent
            z: 0
            onClicked: {
                passwordField.forceActiveFocus();
            }
        }

        // ── Lock Entry Fade + Card Slide-Up ─────────────────────────
        ParallelAnimation {
            id: lockEntryAnim
            NumberAnimation { target: rootItem; property: "opacity"; from: 0.0; to: 1.0; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation { target: shakeTranslate; property: "y"; from: 16; to: 0; duration: 260; easing.type: Easing.OutCubic }
        }

        // ── Unlock Fade Transition ──────────────────────────────────
        Behavior on opacity {
            NumberAnimation { duration: 350; easing.type: Easing.InOutQuad }
        }

        Connections {
            target: typeof bridge !== "undefined" ? bridge : null
            function onUnlockSuccess() {
                if (bridge && bridge.isGreeterMode) {
                    rootItem.opacity = 0.0;
                }
            }
            function onUnlockApproved() {
                rootItem.opacity = 0.0;
            }
            function onAuthFailedChanged() {
                if (bridge.authFailed) {
                    shakeAnim.restart();
                    passwordField.text = "";
                    if (bridge.isGreeterMode || bridge.remainingLockoutSeconds <= 0) {
                        passwordField.forceActiveFocus();
                    }
                }
            }
            function onRemainingLockoutSecondsChanged() {
                if (bridge && !bridge.isGreeterMode && bridge.remainingLockoutSeconds <= 0) {
                    passwordField.forceActiveFocus();
                }
            }
        }

        // ── Top: Clock & Date ───────────────────────────────────────
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: Math.max(72, Math.round(rootWindow.height * 0.11))
            spacing: 8

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: typeof bridge !== "undefined" ? bridge.currentTime : "12:00 PM"
                color: rootWindow.pal.textPrimary
                font.family: "Inter"
                font.pixelSize: 64
                font.weight: Font.Light
                font.letterSpacing: -1.2
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: typeof bridge !== "undefined" ? bridge.currentDate : "Wednesday, September 10"
                color: rootWindow.pal.textSecondary
                font.family: "Inter"
                font.pixelSize: 18
                font.weight: Font.Normal
            }
        }

        // ── Center: Frosted User Profile Card & Password Input ──────
        Item {
            id: loginBox
            width: 340
            height: 292
            anchors.centerIn: parent
            visible: !(typeof bridge !== "undefined" && bridge.switchUserMode)

            JellyFluid {
                id: loginCardGlass
                anchors.fill: parent
                materialType: "popover"
                jellyStyleV1: true
                elevation: 3
                darkMode: rootWindow.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: Theme.jelly.radiusPopup
                shadowEnabled: true
                traceLabel: "LockPasswordCard"
            }

            transform: Translate {
                id: shakeTranslate
                x: 0
                y: 0
            }

            // Crisp anchor-safe horizontal shake on wrong password
            SequentialAnimation {
                id: shakeAnim
                NumberAnimation { target: shakeTranslate; property: "x"; from: 0;   to: -14; duration: 48; easing.type: Easing.OutQuad }
                NumberAnimation { target: shakeTranslate; property: "x"; to:  14; duration: 64; easing.type: Easing.InOutQuad }
                NumberAnimation { target: shakeTranslate; property: "x"; to: -10; duration: 56; easing.type: Easing.InOutQuad }
                NumberAnimation { target: shakeTranslate; property: "x"; to:   8; duration: 52; easing.type: Easing.InOutQuad }
                NumberAnimation { target: shakeTranslate; property: "x"; to:  -4; duration: 46; easing.type: Easing.InOutQuad }
                NumberAnimation { target: shakeTranslate; property: "x"; to:   0; duration: 44; easing.type: Easing.OutCubic }
                onFinished: {
                    if (typeof bridge !== "undefined") {
                        bridge.resetAuthFailed();
                    }
                }
            }

            Column {
                anchors.centerIn: parent
                width: parent.width
                spacing: 14

                // Frosted User Avatar Halo
                Rectangle {
                    width: 82
                    height: 82
                    radius: 41
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: rootWindow.pal.hoverFill
                    border.color: (typeof bridge !== "undefined" && bridge.authFailed)
                                  ? rootWindow.pal.error
                                  : rootWindow.acc.primary
                    border.width: 1.5

                    Rectangle {
                        anchors.centerIn: parent
                        width: 72
                        height: 72
                        radius: 36
                        color: rootWindow.acc.primary
                        border.color: rootWindow.pal.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: (typeof bridge !== "undefined" && bridge.username.length > 0)
                                  ? bridge.username.charAt(0).toUpperCase() : "U"
                            color: rootWindow.acc.btn_text
                            font.family: "Inter"
                            font.pixelSize: 30
                            font.weight: Font.DemiBold
                        }
                    }
                }

                // Username
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: typeof bridge !== "undefined" ? bridge.username : "User"
                    color: rootWindow.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.2
                }

                // Password Capsule Input (Strictly clipped to pill interior)
                Rectangle {
                    id: passInputCapsule
                    width: 280
                    height: 40
                    radius: 20
                    clip: true
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: rootWindow.isDark ? Qt.rgba(19 / 255.0, 18 / 255.0, 16 / 255.0, 0.72) : rootWindow.pal.bgCard
                    border.color: (typeof bridge !== "undefined" && bridge.authFailed)
                                  ? rootWindow.pal.error
                                  : (passwordField.activeFocus ? rootWindow.acc.focus_ring : rootWindow.pal.borderHairline)
                    border.width: passwordField.activeFocus ? 1.5 : 1.0

                    Behavior on border.color {
                        ColorAnimation { duration: 150 }
                    }

                    // Clipped text viewport prevents masked dots overflowing outside left edge
                    Item {
                        id: inputViewport
                        anchors.left: parent.left
                        anchors.leftMargin: 16
                        anchors.right: toggleEyeBtn.left
                        anchors.rightMargin: 6
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        clip: true

                        TextInput {
                            id: passwordField
                            anchors.fill: parent
                            verticalAlignment: TextInput.AlignVCenter
                            echoMode: (rootWindow.showPassword || (typeof bridge !== "undefined" && bridge.promptIsVisible))
                                      ? TextInput.Normal : TextInput.Password
                            autoScroll: true
                            clip: true
                            color: rootWindow.pal.textPrimary
                            selectionColor: rootWindow.acc.selected_tint
                            font.family: "Inter"
                            font.pixelSize: 14
                            enabled: typeof bridge === "undefined" || bridge.isGreeterMode || bridge.remainingLockoutSeconds <= 0
                            opacity: enabled ? 1.0 : 0.45
                            focus: true
                            Component.onCompleted: forceActiveFocus()

                            Keys.onReturnPressed: (event) => {
                                if (typeof bridge !== "undefined" && (bridge.isGreeterMode || bridge.remainingLockoutSeconds <= 0)) {
                                    bridge.authenticate(passwordField.text);
                                }
                                event.accepted = true;
                            }

                            Keys.onEnterPressed: (event) => {
                                if (typeof bridge !== "undefined" && (bridge.isGreeterMode || bridge.remainingLockoutSeconds <= 0)) {
                                    bridge.authenticate(passwordField.text);
                                }
                                event.accepted = true;
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: (typeof bridge !== "undefined" && !bridge.isGreeterMode && bridge.remainingLockoutSeconds > 0)
                                      ? ("Try again in " + bridge.remainingLockoutSeconds + " s")
                                      : ((typeof bridge !== "undefined" && bridge.promptMessage && bridge.promptMessage.length > 0)
                                         ? bridge.promptMessage
                                         : ((typeof bridge !== "undefined" && bridge.isGreeterMode)
                                            ? "Enter password to sign in"
                                            : "Enter password to unlock"))
                                color: rootWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                visible: passwordField.text.length === 0
                            }

                            onAccepted: {
                                if (typeof bridge !== "undefined" && (bridge.isGreeterMode || bridge.remainingLockoutSeconds <= 0)) {
                                    bridge.authenticate(passwordField.text);
                                }
                            }
                        }
                    }

                    // Show/Hide Password Eye Toggle Button
                    Rectangle {
                        id: toggleEyeBtn
                        width: 26
                        height: 26
                        radius: 13
                        anchors.right: submitBtn.left
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: eyeMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"

                        // Vector-clean Canvas Eye Icon (no missing system icon dependency)
                        Canvas {
                            id: eyeCanvas
                            width: 16
                            height: 16
                            anchors.centerIn: parent
                            property bool revealed: rootWindow.showPassword
                            property string strokeCol: eyeMouse.containsMouse ? rootWindow.pal.textPrimary : rootWindow.pal.textSecondary
                            onStrokeColChanged: requestPaint()
                            onRevealedChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d");
                                ctx.clearRect(0, 0, width, height);
                                ctx.strokeStyle = strokeCol;
                                ctx.fillStyle = strokeCol;
                                ctx.lineWidth = 1.4;
                                ctx.lineCap = "round";

                                // Eye outline
                                ctx.beginPath();
                                ctx.moveTo(1.5, 8);
                                ctx.quadraticCurveTo(8, 2.5, 14.5, 8);
                                ctx.quadraticCurveTo(8, 13.5, 1.5, 8);
                                ctx.stroke();

                                // Pupil
                                ctx.beginPath();
                                ctx.arc(8, 8, 2.1, 0, Math.PI * 2);
                                ctx.fill();

                                if (revealed) {
                                    ctx.beginPath();
                                    ctx.moveTo(2.5, 13.5);
                                    ctx.lineTo(13.5, 2.5);
                                    ctx.stroke();
                                }
                            }
                        }

                        MouseArea {
                            id: eyeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onContainsMouseChanged: eyeCanvas.requestPaint()
                            onClicked: {
                                rootWindow.showPassword = !rootWindow.showPassword;
                                passwordField.forceActiveFocus();
                            }
                        }
                    }

                    // Submit / Unlock Arrow Button
                    Rectangle {
                        id: submitBtn
                        width: 28
                        height: 28
                        radius: 14
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property bool isRateLimited: typeof bridge !== "undefined" && !bridge.isGreeterMode && bridge.remainingLockoutSeconds > 0
                        color: isRateLimited
                               ? rootWindow.pal.hoverFill
                               : (submitMouse.containsMouse ? rootWindow.acc.hover : rootWindow.acc.primary)
                        opacity: isRateLimited ? 0.5 : 1.0
                        border.color: rootWindow.pal.borderSubtle
                        border.width: 1

                        Behavior on color {
                            ColorAnimation { duration: 120 }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: submitBtn.isRateLimited
                                  ? (bridge.remainingLockoutSeconds + "s")
                                  : ((typeof bridge !== "undefined" && bridge.isAuthenticating) ? "⋯" : "→")
                            color: submitBtn.isRateLimited ? rootWindow.pal.textSecondary : rootWindow.acc.btn_text
                            font.family: "Inter"
                            font.pixelSize: submitBtn.isRateLimited ? 11 : 14
                            font.bold: true
                        }

                        MouseArea {
                            id: submitMouse
                            anchors.fill: parent
                            enabled: !submitBtn.isRateLimited
                            hoverEnabled: true
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                            onClicked: {
                                if (typeof bridge !== "undefined" && !submitBtn.isRateLimited) {
                                    bridge.authenticate(passwordField.text);
                                }
                            }
                        }
                    }
                }

                // Lock-key indicator pills ("Caps Lock is on" / "Num Lock is off")
                Row {
                    id: lockKeyWarningRow
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    readonly property bool showCaps: typeof bridge !== "undefined" && bridge.capsLockOn
                    readonly property bool showNumOff: typeof bridge !== "undefined" && !bridge.numLockOn && bridge.hasNumpad
                    visible: showCaps || showNumOff

                    Rectangle {
                        visible: lockKeyWarningRow.showCaps
                        height: 24
                        width: capsWarnTxt.implicitWidth + 18
                        radius: 12
                        color: rootWindow.isDark ? Qt.rgba(245/255, 158/255, 11/255, 0.22) : Qt.rgba(217/255, 119/255, 6/255, 0.16)
                        border.color: rootWindow.isDark ? Qt.rgba(251/255, 191/255, 36/255, 0.65) : Qt.rgba(180/255, 83/255, 9/255, 0.55)
                        border.width: 1

                        Text {
                            id: capsWarnTxt
                            anchors.centerIn: parent
                            text: "Caps Lock is on"
                            color: rootWindow.isDark ? "#FCD34D" : "#92400E"
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                    }

                    Rectangle {
                        visible: lockKeyWarningRow.showNumOff
                        height: 24
                        width: numWarnTxt.implicitWidth + 18
                        radius: 12
                        color: rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1

                        Text {
                            id: numWarnTxt
                            anchors.centerIn: parent
                            text: "Num Lock is off"
                            color: rootWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }
                }

                // Error feedback label
                Text {
                    id: errorText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: (typeof bridge !== "undefined" && !bridge.isGreeterMode && bridge.remainingLockoutSeconds > 0)
                          ? ("Too many failed attempts. Try again in " + bridge.remainingLockoutSeconds + " s.")
                          : ((typeof bridge !== "undefined" && bridge.actionError && bridge.actionError.length > 0)
                             ? bridge.actionError
                             : "Incorrect password. Try again.")
                    color: rootWindow.pal.error
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    opacity: (typeof bridge !== "undefined" && (bridge.authFailed || (!bridge.isGreeterMode && bridge.remainingLockoutSeconds > 0) || (bridge.actionError && bridge.actionError.length > 0))) ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity {
                        NumberAnimation { duration: 150 }
                    }
                }
            }
        }

        // ── Center: Inline Account Switcher Card (Crash-Free Switch User) ──
        Item {
            id: accountSwitcherBox
            objectName: "accountSwitcherBox"
            width: 356
            height: Math.min(380, 124 + ((typeof bridge !== "undefined" && bridge.localUsers) ? bridge.localUsers.length : 1) * 58)
            anchors.centerIn: parent
            visible: typeof bridge !== "undefined" && bridge.isGreeterMode && bridge.switchUserMode
            z: 2

            JellyFluid {
                anchors.fill: parent
                materialType: "popover"
                jellyStyleV1: true
                elevation: 3
                darkMode: rootWindow.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: Theme.jelly.radiusPopup
                shadowEnabled: true
                traceLabel: "LockAccountSwitcher"
            }

            Column {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                Row {
                    width: parent.width
                    height: 28

                    Text {
                        width: parent.width - cancelSwitchBtn.width
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Switch Account"
                        color: rootWindow.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        id: cancelSwitchBtn
                        width: 68
                        height: 26
                        radius: 13
                        anchors.verticalCenter: parent.verticalCenter
                        color: cancelSwitchMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: rootWindow.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }

                        MouseArea {
                            id: cancelSwitchMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.cancelSwitchUser();
                                passwordField.forceActiveFocus();
                            }
                        }
                    }
                }

                ListView {
                    id: accountsListView
                    width: parent.width
                    height: parent.height - 84
                    clip: true
                    spacing: 8
                    model: (typeof bridge !== "undefined" && bridge.localUsers) ? bridge.localUsers : []

                    delegate: Rectangle {
                        id: acctRow
                        required property var modelData
                        readonly property bool isCur: modelData.isCurrent === true
                        readonly property bool isSelected: (typeof bridge !== "undefined" && bridge.username === modelData.username)
                        width: accountsListView.width
                        height: 50
                        radius: 12
                        color: acctMouse.containsMouse
                               ? rootWindow.pal.hoverFill
                               : (isSelected ? rootWindow.acc.selected_tint : (rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(0, 0, 0, 0.03)))
                        border.color: isSelected ? rootWindow.acc.primary : rootWindow.pal.borderHairline
                        border.width: isSelected ? 1.5 : 1

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 12
                            spacing: 10

                            Rectangle {
                                width: 32
                                height: 32
                                radius: 16
                                anchors.verticalCenter: parent.verticalCenter
                                color: isSelected ? rootWindow.acc.primary : rootWindow.pal.hoverFill

                                Text {
                                    anchors.centerIn: parent
                                    text: (acctRow.modelData.username && acctRow.modelData.username.length > 0)
                                          ? acctRow.modelData.username.charAt(0).toUpperCase() : "U"
                                    color: isSelected ? rootWindow.acc.btn_text : rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                }
                            }

                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 110
                                spacing: 1

                                Text {
                                    width: parent.width
                                    text: acctRow.modelData.displayName || acctRow.modelData.username
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Text {
                                    width: parent.width
                                    text: "@" + (acctRow.modelData.username || "")
                                    color: rootWindow.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: (!((typeof bridge !== "undefined" && bridge.isGreeterMode)) && acctRow.isCur)
                                      ? "Signed In" : "Select"
                                color: (!((typeof bridge !== "undefined" && bridge.isGreeterMode)) && acctRow.isCur)
                                       ? rootWindow.acc.primary : rootWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                        }

                        MouseArea {
                            id: acctMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.selectLocalUser(acctRow.modelData.username);
                                }
                                passwordField.text = "";
                                passwordField.forceActiveFocus();
                            }
                        }
                    }
                }

                Rectangle {
                    id: greeterJumpBtn
                    width: parent.width
                    height: 32
                    radius: 10
                    color: greeterJumpMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                    border.color: rootWindow.pal.borderHairline
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "Open Login Greeter..."
                        color: rootWindow.acc.primary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: greeterJumpMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.switchToGreeter();
                            }
                        }
                    }
                }
            }
        }

        // ── Bottom Action Pills: Switch User, Restart, Shut Down ─────
        component LockActionPill: Item {
            id: pillRoot
            property string label: ""
            property string iconKind: "switch" // switch | restart | power
            property bool danger: false
            signal triggered()

            width: pillRow.implicitWidth + 28
            height: 36
            scale: pillMouse.pressed ? 0.97 : 1.0
            Behavior on scale { NumberAnimation { duration: 85 } }

            // Flat translucent action pill (no JellyFluid)
            Rectangle {
                anchors.fill: parent
                radius: 18
                color: pillMouse.pressed
                    ? rootWindow.pal.pressedFill
                    : (pillMouse.containsMouse ? rootWindow.pal.hoverFill : rootWindow.pal.glassRowBg)
                border.color: pillMouse.containsMouse
                    ? (pillRoot.danger ? rootWindow.pal.error : rootWindow.acc.primary)
                    : rootWindow.pal.glassRowBorder
                border.width: 1
            }

            Row {
                id: pillRow
                anchors.centerIn: parent
                spacing: 8

                Canvas {
                    id: glyphCanvas
                    width: 15
                    height: 15
                    anchors.verticalCenter: parent.verticalCenter
                    property string kind: pillRoot.iconKind
                    property color strokeColor: pillMouse.containsMouse
                        ? (pillRoot.danger ? rootWindow.pal.error : rootWindow.acc.primary)
                        : rootWindow.pal.textPrimary
                    onStrokeColorChanged: requestPaint()
                    Component.onCompleted: requestPaint()

                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);
                        ctx.strokeStyle = strokeColor.toString();
                        ctx.fillStyle = strokeColor.toString();
                        ctx.lineWidth = 1.5;
                        ctx.lineCap = "round";
                        ctx.lineJoin = "round";

                        if (kind === "switch") {
                            ctx.beginPath();
                            ctx.arc(7.5, 4.7, 2.4, 0, Math.PI * 2);
                            ctx.stroke();
                            ctx.beginPath();
                            ctx.arc(7.5, 13.5, 4.6, Math.PI * 1.15, Math.PI * 1.85);
                            ctx.stroke();
                        } else if (kind === "restart") {
                            ctx.beginPath();
                            ctx.arc(7.5, 7.8, 4.8, -0.35, Math.PI * 1.35);
                            ctx.stroke();
                            ctx.beginPath();
                            ctx.moveTo(11.6, 3.3);
                            ctx.lineTo(12.2, 6.2);
                            ctx.lineTo(9.3, 5.7);
                            ctx.stroke();
                        } else {
                            ctx.beginPath();
                            ctx.arc(7.5, 8.2, 4.7, -Math.PI * 0.25, Math.PI * 1.25);
                            ctx.stroke();
                            ctx.beginPath();
                            ctx.moveTo(7.5, 2.2);
                            ctx.lineTo(7.5, 7.2);
                            ctx.stroke();
                        }
                    }
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: pillRoot.label
                    color: pillMouse.containsMouse
                        ? (pillRoot.danger ? rootWindow.pal.error : rootWindow.pal.textPrimary)
                        : rootWindow.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
            }

            MouseArea {
                id: pillMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: pillRoot.triggered()
            }
        }

        Row {
            id: bottomActionBar
            z: 2
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Math.max(28, Math.round(rootWindow.height * 0.05))
            spacing: 12

            LockActionPill {
                objectName: "lockSwitchUserBtn"
                label: (typeof bridge !== "undefined" && bridge.isGreeterMode) ? "Switch Account" : "Switch User"
                iconKind: "switch"
                onTriggered: if (typeof bridge !== "undefined") bridge.switchUser()
            }

            LockActionPill {
                objectName: "lockLogoutBtn"
                visible: !(typeof bridge !== "undefined" && bridge.isGreeterMode)
                label: "Log Out"
                iconKind: "switch"
                onTriggered: rootWindow.confirmAction = "logout"
            }

            LockActionPill {
                objectName: "lockRestartBtn"
                label: "Restart"
                iconKind: "restart"
                onTriggered: rootWindow.confirmAction = "reboot"
            }

            LockActionPill {
                objectName: "lockShutdownBtn"
                label: "Shut Down"
                iconKind: "power"
                danger: true
                onTriggered: rootWindow.confirmAction = "shutdown"
            }
        }

        // ── Power Action Confirmation Modal Overlay ─────────────────────
        Rectangle {
            id: lockPowerConfirmScrim
            anchors.fill: parent
            z: 50
            visible: rootWindow.confirmAction.length > 0
            color: Qt.rgba(0, 0, 0, rootWindow.isDark ? 0.48 : 0.30)

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    rootWindow.confirmAction = "";
                    passwordField.forceActiveFocus();
                }
            }

            Item {
                anchors.centerIn: parent
                width: 370
                height: 176

                MouseArea {
                    anchors.fill: parent
                    onClicked: {} // consume clicks inside modal card
                }

                // Plain modal card over dim backdrop (no stacked JellyFluid)
                Rectangle {
                    anchors.fill: parent
                    radius: 18
                    color: rootWindow.pal.bgCard
                    border.color: rootWindow.pal.borderHairline
                    border.width: 1
                }

                Column {
                    anchors.fill: parent
                    anchors.margins: 22
                    spacing: 10

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: rootWindow.confirmAction === "shutdown"
                              ? "Shut Down Computer"
                              : (rootWindow.confirmAction === "reboot" ? "Restart Computer" : "Log Out of Session")
                        color: rootWindow.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 16
                        font.bold: true
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: rootWindow.confirmAction === "shutdown"
                              ? "Are you sure you want to shut down your computer now?"
                              : (rootWindow.confirmAction === "reboot"
                                 ? "Are you sure you want to restart your computer now?"
                                 : "Are you sure you want to end your current session?")
                        color: rootWindow.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                    }

                    Item { width: 1; height: 6 }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 14

                        Rectangle {
                            width: 116
                            height: 34
                            radius: 8
                            color: lockCancelMouse.containsMouse ? rootWindow.pal.pressedFill : rootWindow.pal.hoverFill
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: "Cancel"
                                color: rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: lockCancelMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    rootWindow.confirmAction = "";
                                    passwordField.forceActiveFocus();
                                }
                            }
                        }

                        Rectangle {
                            width: 124
                            height: 34
                            radius: 8
                            color: rootWindow.confirmAction === "shutdown"
                                   ? (lockConfirmMouse.containsMouse ? "#B91C1C" : "#DC2626")
                                   : (lockConfirmMouse.containsMouse ? rootWindow.acc.hover : rootWindow.acc.primary)

                            Text {
                                anchors.centerIn: parent
                                text: rootWindow.confirmAction === "shutdown"
                                      ? "Shut Down"
                                      : (rootWindow.confirmAction === "reboot" ? "Restart" : "Log Out")
                                color: rootWindow.confirmAction === "shutdown" ? "#FFFFFF" : rootWindow.acc.btn_text
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.bold: true
                            }

                            MouseArea {
                                id: lockConfirmMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: rootWindow.executeConfirmedPowerAction()
                            }
                        }
                    }
                }
            }
        }
    }
}
