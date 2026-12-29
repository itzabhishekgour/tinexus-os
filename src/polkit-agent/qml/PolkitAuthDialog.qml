// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: root
    readonly property int shakePad: 16
    width: 432 + shakePad * 2
    height: Math.max(250, cardCol.implicitHeight + 44)
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    visible: typeof bridge !== "undefined" && bridge.active

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    property bool showPassword: false
    property real shakeOffset: 0.0
    property real enterOpacity: 0.0
    property real enterScale: 0.94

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
            enterAnim.restart()
            root.focusPasswordField()
            focusTimer.restart()
        } else {
            enterAnim.stop()
            enterOpacity = 0.0
            enterScale = 0.94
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

    ParallelAnimation {
        id: enterAnim
        NumberAnimation { target: root; property: "enterOpacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
        NumberAnimation { target: root; property: "enterScale"; from: 0.94; to: 1.0; duration: 170; easing.type: Easing.OutCubic }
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
        x: root.shakePad + root.shakeOffset
        y: 0
        radius: 16
        opacity: root.enterOpacity
        scale: root.enterScale
        color: root.pal.bgCard
        border.color: root.pal.borderHairline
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
            color: root.pal.borderSubtle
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
                    color: root.acc.selected_tint
                    border.color: root.acc.primary
                    border.width: 1

                    Image {
                        anchors.centerIn: parent
                        width: 22
                        height: 22
                        sourceSize: Qt.size(22, 22)
                        fillMode: Image.PreserveAspectFit
                        source: "image://polkiticon/polkit-shield-lock?color=" + encodeURIComponent(root.acc.primary)
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "Authentication Required"
                        color: root.pal.textPrimary
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: typeof bridge !== "undefined" ? bridge.message : "Enter your password to continue."
                        color: root.pal.textSecondary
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
                color: root.pal.bgSidebar
                border.color: root.pal.borderSubtle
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
                            color: root.pal.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                        Text {
                            text: typeof bridge !== "undefined" ? bridge.userName : "tinexus"
                            color: root.pal.textPrimary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: typeof bridge !== "undefined" ? bridge.detailText : ""
                        color: root.pal.textSecondary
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
                    color: root.pal.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 38
                    radius: 8
                    color: root.pal.bgCanvas
                    border.color: (typeof bridge !== "undefined" && bridge.errorMessage.length > 0)
                                  ? root.pal.error
                                  : (passwordField.activeFocus ? root.acc.focus_ring : root.pal.borderHairline)
                    border.width: passwordField.activeFocus ? 1.5 : 1.0
                    Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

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
                            color: root.pal.textPrimary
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
                                color: root.pal.textDisabled
                                font.pixelSize: 13
                                visible: passwordField.text.length === 0
                            }
                        }

                        Rectangle {
                            width: 28
                            height: 26
                            radius: 6
                            color: eyeMouse.containsMouse ? root.pal.hoverFill : "transparent"
                            visible: typeof bridge === "undefined" || !bridge.echoInput

                            Image {
                                anchors.centerIn: parent
                                width: 16
                                height: 16
                                sourceSize: Qt.size(16, 16)
                                fillMode: Image.PreserveAspectFit
                                source: "image://polkiticon/" + (root.showPassword ? "view-conceal" : "view-reveal") + "?color=" + encodeURIComponent(root.pal.textSecondary)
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
                    color: root.pal.error
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    opacity: text.length > 0 ? 1.0 : 0.0
                    Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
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
                    color: cancelMouse.pressed ? root.pal.pressedFill : (cancelMouse.containsMouse ? root.pal.hoverFill : root.pal.bgSidebar)
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: root.pal.textPrimary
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
                    color: authMouse.pressed ? root.acc.pressed : (authMouse.containsMouse ? root.acc.hover : root.acc.primary)

                    Text {
                        anchors.centerIn: parent
                        text: (typeof bridge !== "undefined" && bridge.busy) ? "Verifying..." : "Authenticate"
                        color: root.acc.btn_text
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
