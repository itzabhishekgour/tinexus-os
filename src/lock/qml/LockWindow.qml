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
    color: "#0B0E14"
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
            tintColor: Qt.rgba(0.04, 0.06, 0.09, 0.72)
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
                color: "#FFFFFF"
                font.family: "Inter"
                font.pixelSize: 64
                font.weight: Font.Light
                font.letterSpacing: -1.2
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: typeof bridge !== "undefined" ? bridge.currentDate : "Wednesday, September 10"
                color: Qt.rgba(1, 1, 1, 0.85)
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
                    color: Qt.rgba(1, 1, 1, 0.14)
                    border.color: (typeof bridge !== "undefined" && bridge.authFailed)
                                  ? Qt.rgba(239 / 255.0, 68 / 255.0, 68 / 255.0, 0.70)
                                  : Qt.rgba(56 / 255.0, 189 / 255.0, 248 / 255.0, 0.45)
                    border.width: 1.5

                    Rectangle {
                        anchors.centerIn: parent
                        width: 72
                        height: 72
                        radius: 36
                        gradient: Gradient {
                            GradientStop { position: 0.0; color: Qt.rgba(56 / 255.0, 189 / 255.0, 248 / 255.0, 0.28) }
                            GradientStop { position: 1.0; color: Qt.rgba(37 / 255.0, 99 / 255.0, 235 / 255.0, 0.32) }
                        }
                        border.color: Qt.rgba(1, 1, 1, 0.20)
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: (typeof bridge !== "undefined" && bridge.username.length > 0)
                                  ? bridge.username.charAt(0).toUpperCase() : "U"
                            color: "#FFFFFF"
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
                    color: "#F8FAFC"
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
                    color: Qt.rgba(11 / 255.0, 14 / 255.0, 20 / 255.0, 0.56)
                    border.color: (typeof bridge !== "undefined" && bridge.authFailed)
                                  ? "#EF4444"
                                  : (passwordField.activeFocus ? "#38BDF8" : Qt.rgba(1, 1, 1, 0.22))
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
                            color: "#F8FAFC"
                            selectionColor: Qt.rgba(56 / 255.0, 189 / 255.0, 248 / 255.0, 0.35)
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
                                color: Qt.rgba(1, 1, 1, 0.42)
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
                        color: eyeMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : "transparent"

                        // Vector-clean Canvas Eye Icon (no missing system icon dependency)
                        Canvas {
                            id: eyeCanvas
                            width: 16
                            height: 16
                            anchors.centerIn: parent
                            property bool revealed: rootWindow.showPassword
                            onRevealedChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d");
                                ctx.clearRect(0, 0, width, height);
                                ctx.strokeStyle = eyeMouse.containsMouse ? "#F8FAFC" : "#94A3B8";
                                ctx.fillStyle = eyeMouse.containsMouse ? "#F8FAFC" : "#94A3B8";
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

                                // Slash when hidden? Wait: standard eye means show, slash when revealed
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
                        color: submitMouse.containsMouse ? "#0284C7" : "#2563EB"
                        border.color: Qt.rgba(1, 1, 1, 0.18)
                        border.width: 1

                        Behavior on color {
                            ColorAnimation { duration: 120 }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: (typeof bridge !== "undefined" && bridge.isAuthenticating) ? "⋯" : "→"
                            color: "#FFFFFF"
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
                    color: "#F87171"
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
