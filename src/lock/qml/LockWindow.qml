// ============================================================================
// LockWindow.qml — Qt6 / QML Lock Screen with LiquidGlass & PAM Integration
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
    color: pal.bgCanvas
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    property bool showPassword: false

    Component.onCompleted: {
        passwordField.forceActiveFocus();
    }

    // ── Root Item for Global Focus and Key Handling ─────────────
    Item {
        id: rootItem
        anchors.fill: parent
        focus: true

        Keys.onReturnPressed: (event) => {
            if (typeof bridge !== "undefined") {
                bridge.authenticate(passwordField.text);
            }
            event.accepted = true;
        }

        Keys.onEnterPressed: (event) => {
            if (typeof bridge !== "undefined") {
                bridge.authenticate(passwordField.text);
            }
            event.accepted = true;
        }

        Keys.onEscapePressed: (event) => {
            passwordField.text = "";
            rootWindow.showPassword = false;
            event.accepted = true;
        }

        // ── Full-Screen Frosted Glass Material ──────────────────────
        LiquidGlass {
            id: bgGlass
            anchors.fill: parent
            materialType: "fullscreen"
            blurAmount: 60.0
            fluidOpacity: rootWindow.isDark ? 0.72 : 0.78
            cornerRadius: 0
        }

        // Clicking anywhere on screen refocuses the password input
        MouseArea {
            anchors.fill: parent
            z: 0
            onClicked: {
                passwordField.forceActiveFocus();
            }
        }

        // ── Unlock Fade Transition ──────────────────────────────────
        Behavior on opacity {
            NumberAnimation { duration: 350; easing.type: Easing.InOutQuad }
        }

        Connections {
            target: typeof bridge !== "undefined" ? bridge : null
            function onUnlockSuccess() {
                rootWindow.opacity = 0.0;
                exitTimer.start();
            }
            function onAuthFailedChanged() {
                if (bridge.authFailed) {
                    shakeAnim.restart();
                    passwordField.text = "";
                    passwordField.forceActiveFocus();
                }
            }
        }

        Timer {
            id: exitTimer
            interval: 350
            onTriggered: Qt.quit()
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
            height: 256
            anchors.centerIn: parent

            transform: Translate {
                id: shakeTranslate
                x: 0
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
                            echoMode: rootWindow.showPassword ? TextInput.Normal : TextInput.Password
                            autoScroll: true
                            clip: true
                            color: rootWindow.pal.textPrimary
                            selectionColor: rootWindow.acc.selected_tint
                            font.family: "Inter"
                            font.pixelSize: 14
                            focus: true
                            Component.onCompleted: forceActiveFocus()

                            Keys.onReturnPressed: (event) => {
                                if (typeof bridge !== "undefined") {
                                    bridge.authenticate(passwordField.text);
                                }
                                event.accepted = true;
                            }

                            Keys.onEnterPressed: (event) => {
                                if (typeof bridge !== "undefined") {
                                    bridge.authenticate(passwordField.text);
                                }
                                event.accepted = true;
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Enter password to unlock"
                                color: rootWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                visible: passwordField.text.length === 0
                            }

                            onAccepted: {
                                if (typeof bridge !== "undefined") {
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
                        color: submitMouse.containsMouse ? rootWindow.acc.hover : rootWindow.acc.primary
                        border.color: rootWindow.pal.borderSubtle
                        border.width: 1

                        Behavior on color {
                            ColorAnimation { duration: 120 }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: (typeof bridge !== "undefined" && bridge.isAuthenticating) ? "⋯" : "→"
                            color: rootWindow.acc.btn_text
                            font.family: "Inter"
                            font.pixelSize: 14
                            font.bold: true
                        }

                        MouseArea {
                            id: submitMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.authenticate(passwordField.text);
                                }
                            }
                        }
                    }
                }

                // Error feedback label
                Text {
                    id: errorText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Incorrect password. Try again."
                    color: rootWindow.pal.error
                    font.family: "Inter"
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    opacity: (typeof bridge !== "undefined" && bridge.authFailed) ? 1.0 : 0.0
                    visible: opacity > 0.01
                    Behavior on opacity {
                        NumberAnimation { duration: 150 }
                    }
                }
            }
        }
    }
}
