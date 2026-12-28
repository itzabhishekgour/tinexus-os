// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// Main.qml — Tinexus OS Native Wayland Greeter Theme for SDDM (Qt6 / QML)
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtCore

Rectangle {
    id: root
    width: Screen.width > 0 ? Screen.width : 1920
    height: Screen.height > 0 ? Screen.height : 1080
    color: "#111215"

    readonly property color bgCanvas: "#111215"
    readonly property color textPrimary: "#F4F5F7"
    readonly property color textSecondary: "#A2A8B4"
    readonly property color accentPrimary: "#4E88EB"
    readonly property color accentHover: "#649AF2"
    readonly property color accentBtnText: "#111215"
    readonly property color errorColor: "#F26D6D"
    readonly property color hoverFill: Qt.rgba(1, 1, 1, 0.10)
    readonly property color borderHairline: Qt.rgba(1, 1, 1, 0.14)

    property bool showPassword: false
    property bool userPickerOpen: false
    property bool authFailed: false
    property bool isAuthenticating: false
    property string errorMessage: ""
    property bool capsLockOn: false
    property bool numLockOn: true
    property bool hasNumpad: true
    property string lockKeysUrl: ""
    property bool lockKeysXhrDisabled: false
    property int lockKeysXhrFailures: 0
    property bool lockKeysXhrSeenData: false
    property bool lockKeysXhrInFlight: false
    property int currentUserIdx: (typeof userModel !== "undefined" && userModel && userModel.lastIndex >= 0) ? userModel.lastIndex : 0
    property string selectedUsername: ""
    property string selectedDisplayName: ""
    property int currentSessionIdx: {
        if (typeof sessionModel === "undefined" || !sessionModel) return 0;
        var last = sessionModel.lastIndex;
        return (last >= 0 && last < sessionModel.count) ? last : 0;
    }

    function syncKeyboardObject() {
        if (typeof keyboard === "undefined" || !keyboard || root.lockKeysXhrSeenData) return;
        if (typeof keyboard.capsLock === "boolean") {
            root.capsLockOn = keyboard.capsLock;
        }
        if (typeof keyboard.numLock === "boolean") {
            root.numLockOn = keyboard.numLock;
        }
    }

    function syncSelectedUser() {
        if (typeof userModel === "undefined" || !userModel || userModel.count <= 0) {
            selectedUsername = "tinexus";
            selectedDisplayName = "Tinexus";
            return;
        }
        var idx = currentUserIdx;
        if (idx < 0 || idx >= userModel.count) idx = 0;
        currentUserIdx = idx;
        var modelIdx = userModel.index(idx, 0);
        var uname = userModel.data(modelIdx, Qt.UserRole + 1); // NameRole
        var rname = userModel.data(modelIdx, Qt.UserRole + 2); // RealNameRole
        selectedUsername = (uname && String(uname).length > 0) ? String(uname) : (userModel.lastUser || "tinexus");
        selectedDisplayName = (rname && String(rname).length > 0) ? String(rname) : selectedUsername;
    }

    function doLogin() {
        if (typeof sddm === "undefined") return;
        if (isAuthenticating) return;
        isAuthenticating = true;
        authFailed = false;
        errorMessage = "";
        var targetUser = selectedUsername.length > 0 ? selectedUsername : "tinexus";
        sddm.login(targetUser, passwordField.text, currentSessionIdx);
    }

    Component.onCompleted: {
        syncSelectedUser();
        syncKeyboardObject();
        if (typeof sddm !== "undefined") {
            // Try live lock-key state JSON published by tinexus-greeter-comp in same-UID XDG_RUNTIME_DIR.
            // If Qt blocks local file:// XHR (when SDDM does not forward QML_XHR_ALLOW_FILE_READ=1),
            // disable polling after 2 failed attempts and rely on SDDM's built-in keyboard object
            // for Caps Lock and Num Lock with zero journal spam. Keep hasNumpad conservatively true
            // so "Num Lock is off" is never hidden when hardware capability cannot be queried.
            var rt = String(StandardPaths.writableLocation(StandardPaths.RuntimeLocation) || "");
            if (rt.length > 0) {
                lockKeysUrl = (rt.indexOf("file://") === 0 ? rt : ("file://" + rt)) + "/tinexus/lock-keys.json";
            }
        }
        passwordField.forceActiveFocus();
    }

    function noteLockKeysXhrFailure() {
        if (root.lockKeysXhrSeenData) return;
        root.lockKeysXhrFailures += 1;
        if (root.lockKeysXhrFailures >= 2) {
            root.lockKeysXhrDisabled = true;
            // SDDM's QML keyboard object does not expose physical numpad presence,
            // so match wlroots_backend.cpp's conservative default and keep hasNumpad=true.
            root.hasNumpad = true;
            root.syncKeyboardObject();
        }
    }

    function pollLockKeys() {
        if (root.lockKeysXhrDisabled) return;
        var url = root.lockKeysUrl;
        if (!url || url.length === 0) return;
        // Qt 6 silently drops blocked local file:// XHR without always invoking
        // onreadystatechange(DONE) or throwing, so count a stalled request as a failure.
        if (root.lockKeysXhrInFlight && !root.lockKeysXhrSeenData) {
            root.lockKeysXhrInFlight = false;
            root.noteLockKeysXhrFailure();
            if (root.lockKeysXhrDisabled) return;
        }
        try {
            var xhr = new XMLHttpRequest();
            xhr.open("GET", url, true);
            root.lockKeysXhrInFlight = true;
            xhr.onreadystatechange = function() {
                if (xhr.readyState !== XMLHttpRequest.DONE) return;
                root.lockKeysXhrInFlight = false;
                if ((xhr.status === 200 || xhr.status === 0) && xhr.responseText && xhr.responseText.length >= 2) {
                    try {
                        var obj = JSON.parse(xhr.responseText);
                        root.lockKeysXhrSeenData = true;
                        root.lockKeysXhrFailures = 0;
                        if (typeof obj.caps === "boolean") root.capsLockOn = obj.caps;
                        if (typeof obj.num === "boolean") root.numLockOn = obj.num;
                        if (typeof obj.hasNumpad === "boolean") root.hasNumpad = obj.hasNumpad;
                        return;
                    } catch (e) {}
                }
                root.noteLockKeysXhrFailure();
            };
            xhr.send();
        } catch (e) {
            root.lockKeysXhrInFlight = false;
            root.noteLockKeysXhrFailure();
        }
    }

    Connections {
        target: typeof keyboard !== "undefined" ? keyboard : null
        function onCapsLockStateChanged() {
            if (!root.lockKeysXhrSeenData && typeof keyboard.capsLock === "boolean") {
                root.capsLockOn = keyboard.capsLock;
            }
        }
        function onNumLockStateChanged() {
            if (!root.lockKeysXhrSeenData && typeof keyboard.numLock === "boolean") {
                root.numLockOn = keyboard.numLock;
            }
        }
    }

    Timer {
        interval: 200
        running: root.lockKeysUrl.length > 0 && !root.lockKeysXhrDisabled
        repeat: true
        onTriggered: root.pollLockKeys()
    }

    Connections {
        target: typeof sddm !== "undefined" ? sddm : null
        function onLoginFailed() {
            root.isAuthenticating = false;
            root.authFailed = true;
            root.errorMessage = "Incorrect password. Try again.";
            shakeAnim.restart();
            passwordField.text = "";
            passwordField.forceActiveFocus();
        }
        function onLoginSucceeded() {
            root.isAuthenticating = false;
            root.authFailed = false;
            root.errorMessage = "";
            fadeOutAnim.start();
        }
        function onInformationMessage(message) {
            if (message && message.length > 0) {
                root.errorMessage = message;
            }
        }
    }

    NumberAnimation {
        id: fadeOutAnim
        target: root
        property: "opacity"
        to: 0.0
        duration: 240
        easing.type: Easing.InOutCubic
    }

    // Clock timer
    property string currentTimeStr: Qt.formatDateTime(new Date(), "h:mm AP")
    property string currentDateStr: Qt.formatDateTime(new Date(), "dddd, MMMM d")
    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: {
            var now = new Date();
            root.currentTimeStr = Qt.formatDateTime(now, "h:mm AP");
            root.currentDateStr = Qt.formatDateTime(now, "dddd, MMMM d");
        }
    }

    // Backdrop Wallpaper
    Image {
        id: wallpaperBg
        anchors.fill: parent
        source: "background.png"
        fillMode: Image.PreserveAspectCrop
        smooth: true
    }

    // Frosted obsidian atmospheric scrim (60% dim + subtle radial depth)
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(14 / 255.0, 15 / 255.0, 19 / 255.0, 0.54) }
            GradientStop { position: 1.0; color: Qt.rgba(12 / 255.0, 13 / 255.0, 16 / 255.0, 0.72) }
        }
    }

    MouseArea {
        anchors.fill: parent
        onClicked: passwordField.forceActiveFocus()
    }

    // Top Clock & Date
    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Math.max(72, Math.round(root.height * 0.11))
        spacing: 8

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.currentTimeStr
            color: root.textPrimary
            font.family: "Inter"
            font.pixelSize: 64
            font.weight: Font.Light
            font.letterSpacing: -1.2
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.currentDateStr
            color: root.textSecondary
            font.family: "Inter"
            font.pixelSize: 18
        }
    }

    // Center Login Card
    Item {
        id: loginBox
        width: 340
        height: 270
        anchors.centerIn: parent
        visible: !root.userPickerOpen

        transform: Translate { id: shakeTranslate; x: 0 }

        SequentialAnimation {
            id: shakeAnim
            NumberAnimation { target: shakeTranslate; property: "x"; from: 0; to: -14; duration: 48; easing.type: Easing.OutQuad }
            NumberAnimation { target: shakeTranslate; property: "x"; to: 14; duration: 64; easing.type: Easing.InOutQuad }
            NumberAnimation { target: shakeTranslate; property: "x"; to: -10; duration: 56; easing.type: Easing.InOutQuad }
            NumberAnimation { target: shakeTranslate; property: "x"; to: 8; duration: 52; easing.type: Easing.InOutQuad }
            NumberAnimation { target: shakeTranslate; property: "x"; to: -4; duration: 46; easing.type: Easing.InOutQuad }
            NumberAnimation { target: shakeTranslate; property: "x"; to: 0; duration: 44; easing.type: Easing.OutCubic }
        }

        Column {
            anchors.centerIn: parent
            width: parent.width
            spacing: 14

            // Avatar Halo
            Rectangle {
                width: 82
                height: 82
                radius: 41
                anchors.horizontalCenter: parent.horizontalCenter
                color: root.hoverFill
                border.color: root.authFailed ? root.errorColor : root.accentPrimary
                border.width: 1.5

                Rectangle {
                    anchors.centerIn: parent
                    width: 72
                    height: 72
                    radius: 36
                    color: root.accentPrimary
                    border.color: Qt.rgba(1, 1, 1, 0.20)
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: root.selectedUsername.length > 0 ? root.selectedUsername.charAt(0).toUpperCase() : "U"
                        color: root.accentBtnText
                        font.family: "Inter"
                        font.pixelSize: 30
                        font.weight: Font.DemiBold
                    }
                }
            }

            // Display Name + @username
            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 2

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.selectedDisplayName
                    color: root.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "@" + root.selectedUsername
                    color: root.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                }
            }

            // Password Capsule Input
            Rectangle {
                id: passCapsule
                width: 284
                height: 40
                radius: 20
                clip: true
                anchors.horizontalCenter: parent.horizontalCenter
                color: Qt.rgba(19 / 255.0, 18 / 255.0, 16 / 255.0, 0.78)
                border.color: root.authFailed
                              ? root.errorColor
                              : (passwordField.activeFocus ? root.accentPrimary : root.borderHairline)
                border.width: passwordField.activeFocus ? 1.5 : 1.0

                Item {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: eyeBtn.left
                    anchors.rightMargin: 6
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    clip: true

                    TextInput {
                        id: passwordField
                        anchors.fill: parent
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: root.showPassword ? TextInput.Normal : TextInput.Password
                        autoScroll: true
                        clip: true
                        color: root.textPrimary
                        selectionColor: Qt.rgba(78 / 255.0, 136 / 255.0, 235 / 255.0, 0.35)
                        font.family: "Inter"
                        font.pixelSize: 14
                        focus: true

                        Keys.onReturnPressed: (event) => { root.doLogin(); event.accepted = true; }
                        Keys.onEnterPressed: (event) => { root.doLogin(); event.accepted = true; }
                        onAccepted: root.doLogin()

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "Enter password to sign in"
                            color: root.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 13
                            elide: Text.ElideRight
                            visible: passwordField.text.length === 0
                        }
                    }
                }

                // Show/Hide Password Eye Toggle
                Rectangle {
                    id: eyeBtn
                    width: 26
                    height: 26
                    radius: 13
                    anchors.right: submitBtn.left
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    color: eyeMouse.containsMouse ? root.hoverFill : "transparent"

                    Canvas {
                        id: eyeCanvas
                        width: 16
                        height: 16
                        anchors.centerIn: parent
                        property bool revealed: root.showPassword
                        onRevealedChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.strokeStyle = "#A2A8B4";
                            ctx.fillStyle = "#A2A8B4";
                            ctx.lineWidth = 1.4;
                            ctx.lineCap = "round";
                            ctx.beginPath();
                            ctx.moveTo(1.5, 8);
                            ctx.quadraticCurveTo(8, 2.5, 14.5, 8);
                            ctx.quadraticCurveTo(8, 13.5, 1.5, 8);
                            ctx.stroke();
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
                        onClicked: {
                            root.showPassword = !root.showPassword;
                            passwordField.forceActiveFocus();
                        }
                    }
                }

                // Submit Arrow
                Rectangle {
                    id: submitBtn
                    width: 28
                    height: 28
                    radius: 14
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    color: submitMouse.containsMouse ? root.accentHover : root.accentPrimary

                    Text {
                        anchors.centerIn: parent
                        text: root.isAuthenticating ? "..." : "→"
                        color: root.accentBtnText
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.bold: true
                    }

                    MouseArea {
                        id: submitMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.doLogin()
                    }
                }
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                visible: root.capsLockOn || (!root.numLockOn && root.hasNumpad)

                Rectangle {
                    visible: root.capsLockOn
                    height: 24
                    width: greeterCapsTxt.implicitWidth + 18
                    radius: 12
                    color: Qt.rgba(245/255, 158/255, 11/255, 0.24)
                    border.color: Qt.rgba(251/255, 191/255, 36/255, 0.68)
                    border.width: 1

                    Text {
                        id: greeterCapsTxt
                        anchors.centerIn: parent
                        text: "Caps Lock is on"
                        color: "#FCD34D"
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }

                Rectangle {
                    visible: !root.numLockOn && root.hasNumpad
                    height: 24
                    width: greeterNumTxt.implicitWidth + 18
                    radius: 12
                    color: Qt.rgba(1, 1, 1, 0.12)
                    border.color: root.borderHairline
                    border.width: 1

                    Text {
                        id: greeterNumTxt
                        anchors.centerIn: parent
                        text: "Num Lock is off"
                        color: root.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }
                }
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.errorMessage
                color: root.errorColor
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.Medium
                visible: root.errorMessage.length > 0
            }
        }
    }

    // Center User Switcher Card
    Rectangle {
        id: userPickerBox
        width: 356
        height: Math.min(400, 118 + ((typeof userModel !== "undefined" && userModel) ? userModel.count : 1) * 58)
        anchors.centerIn: parent
        visible: root.userPickerOpen
        radius: 18
        color: Qt.rgba(24 / 255.0, 25 / 255.0, 30 / 255.0, 0.92)
        border.color: root.borderHairline
        border.width: 1

        Column {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            Row {
                width: parent.width
                height: 28

                Text {
                    width: parent.width - 68
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Select Account"
                    color: root.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    width: 68
                    height: 26
                    radius: 13
                    anchors.verticalCenter: parent.verticalCenter
                    color: cancelPickerMouse.containsMouse ? root.hoverFill : "transparent"
                    border.color: root.borderHairline
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: root.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                    }

                    MouseArea {
                        id: cancelPickerMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.userPickerOpen = false;
                            passwordField.forceActiveFocus();
                        }
                    }
                }
            }

            ListView {
                id: usersList
                width: parent.width
                height: parent.height - 44
                clip: true
                spacing: 8
                model: (typeof userModel !== "undefined") ? userModel : null

                delegate: Rectangle {
                    required property int index
                    required property var model
                    readonly property string uname: model.name || ""
                    readonly property string rname: model.realName || model.name || "User"
                    readonly property bool isSel: index === root.currentUserIdx
                    width: usersList.width
                    height: 50
                    radius: 12
                    color: userRowMouse.containsMouse
                           ? root.hoverFill
                           : (isSel ? Qt.rgba(78 / 255.0, 136 / 255.0, 235 / 255.0, 0.22) : Qt.rgba(1, 1, 1, 0.04))
                    border.color: isSel ? root.accentPrimary : root.borderHairline
                    border.width: isSel ? 1.5 : 1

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
                            color: isSel ? root.accentPrimary : root.hoverFill

                            Text {
                                anchors.centerIn: parent
                                text: uname.length > 0 ? uname.charAt(0).toUpperCase() : "U"
                                color: isSel ? root.accentBtnText : root.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                        }

                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 108
                            spacing: 1

                            Text {
                                width: parent.width
                                text: rname
                                color: root.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Text {
                                width: parent.width
                                text: "@" + uname
                                color: root.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                    }

                    MouseArea {
                        id: userRowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.currentUserIdx = index;
                            root.syncSelectedUser();
                            root.userPickerOpen = false;
                            root.authFailed = false;
                            root.errorMessage = "";
                            passwordField.text = "";
                            passwordField.forceActiveFocus();
                        }
                    }
                }
            }
        }
    }

    // Bottom Action Pills
    component ActionPill: Rectangle {
        id: apRoot
        property string label: ""
        property bool danger: false
        signal triggered()

        width: apText.implicitWidth + 28
        height: 36
        radius: 18
        color: apMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(20 / 255.0, 21 / 255.0, 25 / 255.0, 0.78)
        border.color: apMouse.containsMouse ? (apRoot.danger ? root.errorColor : root.accentPrimary) : root.borderHairline
        border.width: 1

        Text {
            id: apText
            anchors.centerIn: parent
            text: apRoot.label
            color: (apMouse.containsMouse && apRoot.danger) ? root.errorColor : root.textPrimary
            font.family: "Inter"
            font.pixelSize: 12
            font.weight: Font.Medium
        }

        MouseArea {
            id: apMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: apRoot.triggered()
        }
    }

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Math.max(28, Math.round(root.height * 0.05))
        spacing: 12

        ActionPill {
            label: "Switch Account"
            visible: typeof userModel !== "undefined" && userModel && userModel.count > 1
            onTriggered: {
                root.userPickerOpen = !root.userPickerOpen;
                if (!root.userPickerOpen) passwordField.forceActiveFocus();
            }
        }

        ActionPill {
            label: "Restart"
            onTriggered: if (typeof sddm !== "undefined") sddm.reboot()
        }

        ActionPill {
            label: "Shut Down"
            danger: true
            onTriggered: if (typeof sddm !== "undefined") sddm.powerOff()
        }
    }
}
