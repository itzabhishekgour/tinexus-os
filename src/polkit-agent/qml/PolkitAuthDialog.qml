import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Window {
    id: root
    width: 432
    height: Math.max(250, cardCol.implicitHeight + 44)
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    visible: typeof bridge !== "undefined" && bridge.active

    property bool showPassword: false
    property real shakeOffset: 0.0

    function focusPasswordField() {
        if (root.visible) {
            passwordField.forceActiveFocus()
        }
    }

    Timer {
        id: focusTimer
        interval: 45
        repeat: false
        onTriggered: root.focusPasswordField()
    }

    onVisibleChanged: {
        if (visible) {
            showPassword = false
            passwordField.text = ""
            root.focusPasswordField()
            focusTimer.restart()
        } else {
            focusTimer.stop()
        }
    }

    onActiveChanged: {
        if (active && visible) {
            root.focusPasswordField()
            focusTimer.restart()
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onClearPasswordInput() {
            passwordField.text = ""
            root.focusPasswordField()
            focusTimer.restart()
        }
        function onAuthFailedShake() {
            shakeAnim.restart()
            root.focusPasswordField()
            focusTimer.restart()
        }
    }

    SequentialAnimation {
        id: shakeAnim
        NumberAnimation { target: root; property: "shakeOffset"; to: -12; duration: 48; easing.type: Easing.OutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 11; duration: 56; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: -8; duration: 52; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 5; duration: 48; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 0; duration: 44; easing.type: Easing.OutQuad }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible
        onActivated: if (typeof bridge !== "undefined") bridge.cancelPrompt()
    }

    // Centered Frosted-Glass Authentication Card (compact centered LayerOverlay window)
    Rectangle {
        id: card
        width: 432
        height: root.height
        x: root.shakeOffset
        y: 0
        radius: 16
        color: "#F0171A21"
        border.color: "#38FFFFFF"
        border.width: 1
        focus: true

        // Inner top specular hairline
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 1
            height: 1
            radius: 15
            color: "#18FFFFFF"
        }

        MouseArea {
            z: -1
            anchors.fill: parent
            onClicked: root.focusPasswordField()
        }

        FocusScope {
            id: cardFocusScope
            anchors.fill: parent
            focus: true

            ColumnLayout {
                id: cardCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 22
                spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    width: 44
                    height: 44
                    radius: 12
                    color: "#220A84FF"
                    border.color: "#550A84FF"
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "🛡"
                        font.pixelSize: 20
                        color: "#64D2FF"
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "Authentication Required"
                        color: "#F5F5F7"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: typeof bridge !== "undefined" ? bridge.message : "Enter your password to continue."
                        color: "#C7C7CC"
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // Target command / action pill
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: detailCol.implicitHeight + 16
                radius: 8
                color: "#14FFFFFF"
                border.color: "#1AFFFFFF"
                border.width: 1

                ColumnLayout {
                    id: detailCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 10
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            text: "User:"
                            color: "#8E8E93"
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                        Text {
                            text: typeof bridge !== "undefined" ? bridge.userName : "tinexus"
                            color: "#F5F5F7"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: typeof bridge !== "undefined" ? bridge.detailText : ""
                        color: "#98989D"
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        visible: text.length > 0
                    }
                }
            }

            // Password Input Row
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: typeof bridge !== "undefined" ? bridge.promptLabel : "Password"
                    color: "#AEAEB2"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 38
                    radius: 8
                    color: "#1B1E27"
                    border.color: (typeof bridge !== "undefined" && bridge.errorMessage.length > 0)
                                  ? "#FF453A"
                                  : (passwordField.activeFocus ? "#0A84FF" : "#28FFFFFF")
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 6

                        TextInput {
                            id: passwordField
                            focus: true
                            activeFocusOnTab: true
                            KeyNavigation.tab: passwordField
                            Layout.fillWidth: true
                            color: "#F5F5F7"
                            font.pixelSize: 13
                            echoMode: (typeof bridge !== "undefined" && bridge.echoInput) || root.showPassword
                                      ? TextInput.Normal
                                      : TextInput.Password
                            selectByMouse: true
                            verticalAlignment: TextInput.AlignVCenter
                            enabled: typeof bridge === "undefined" || !bridge.busy
                            Keys.onReturnPressed: {
                                if (typeof bridge !== "undefined") bridge.submitPassword(passwordField.text)
                            }
                            Keys.onEnterPressed: {
                                if (typeof bridge !== "undefined") bridge.submitPassword(passwordField.text)
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Enter password..."
                                color: "#636366"
                                font.pixelSize: 13
                                visible: passwordField.text.length === 0
                            }
                        }

                        Rectangle {
                            width: 28
                            height: 26
                            radius: 6
                            color: eyeMouse.containsMouse ? "#1EFFFFFF" : "transparent"
                            visible: typeof bridge === "undefined" || !bridge.echoInput

                            Text {
                                anchors.centerIn: parent
                                text: root.showPassword ? "🙈" : "👁"
                                color: "#AEAEB2"
                                font.pixelSize: 13
                            }

                            MouseArea {
                                id: eyeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.showPassword = !root.showPassword
                                    passwordField.forceActiveFocus()
                                }
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: typeof bridge !== "undefined" ? bridge.errorMessage : ""
                    color: "#FF6961"
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }
            }

            // Action Buttons
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 92
                    height: 34
                    radius: 8
                    focus: false
                    activeFocusOnTab: false
                    color: cancelMouse.pressed ? "#2AFFFFFF" : (cancelMouse.containsMouse ? "#1FFFFFFF" : "#14FFFFFF")
                    border.color: "#24FFFFFF"
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: "#E5E5EA"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: cancelMouse
                        anchors.fill: parent
                        focus: false
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof bridge !== "undefined") bridge.cancelPrompt()
                    }
                }

                Rectangle {
                    width: 124
                    height: 34
                    radius: 8
                    focus: false
                    activeFocusOnTab: false
                    opacity: (typeof bridge !== "undefined" && bridge.busy) ? 0.6 : 1.0
                    color: authMouse.pressed ? "#0066CC" : (authMouse.containsMouse ? "#1F8FFF" : "#0A84FF")

                    Text {
                        anchors.centerIn: parent
                        text: (typeof bridge !== "undefined" && bridge.busy) ? "Verifying..." : "Authenticate"
                        color: "#FFFFFF"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: authMouse
                        anchors.fill: parent
                        focus: false
                        hoverEnabled: true
                        preventStealing: true
                        enabled: typeof bridge === "undefined" || !bridge.busy
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof bridge !== "undefined") bridge.submitPassword(passwordField.text)
                    }
                }
            }
            }
        }
    }
}
