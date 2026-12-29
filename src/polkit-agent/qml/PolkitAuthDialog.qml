// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: root
    readonly property int shakePad: 16
    readonly property int cardWidth: 400
    width: cardWidth + shakePad * 2
    height: Math.min(720, Math.max(300, cardCol.implicitHeight + 52))
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    visible: typeof bridge !== "undefined" && bridge.active

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool isCommandPrompt: typeof bridge !== "undefined" && bridge.isCommandPrompt
    readonly property bool appVerified: typeof bridge !== "undefined" && bridge.appVerified
    readonly property bool commandMissing: typeof bridge !== "undefined" && bridge.commandMissing
    readonly property bool canSubmit: typeof bridge === "undefined" || bridge.canSubmit
    readonly property string categoryTint: typeof bridge !== "undefined" ? bridge.categoryTint : "accent"
    readonly property bool hasError: typeof bridge !== "undefined" && bridge.errorMessage.length > 0
    readonly property bool detailsOpen: typeof bridge !== "undefined" && bridge.detailsExpanded

    readonly property color amberFg: root.isDark ? "#F5A623" : "#B45309"
    readonly property color amberBg: root.isDark ? Qt.rgba(0.96, 0.65, 0.14, 0.16) : Qt.rgba(0.71, 0.33, 0.04, 0.12)
    readonly property color amberBorder: root.isDark ? Qt.rgba(0.96, 0.65, 0.14, 0.50) : Qt.rgba(0.71, 0.33, 0.04, 0.45)
    readonly property color amberBtn: root.isDark ? "#8A5A1A" : "#B45309"
    readonly property color amberBtnHover: root.isDark ? "#9E671F" : "#9A4507"
    readonly property color amberBtnText: "#FFFFFF"

    readonly property color greenTileBg: root.isDark ? "#2E7D55" : "#1D6F48"
    readonly property color neutralTileBg: root.isDark ? "#4B4B52" : "#6B6A66"

    readonly property color squircleBg: {
        if (root.isCommandPrompt) return root.amberBg
        if (root.appVerified && root.categoryTint === "green") return root.greenTileBg
        if (root.appVerified && root.categoryTint === "neutral") return root.neutralTileBg
        if (root.appVerified && root.categoryTint === "amber") return root.amberBg
        return root.acc.primary
    }
    readonly property color squircleBorder: root.isCommandPrompt ? root.amberBorder : "transparent"
    readonly property color squircleIconTint: {
        if (root.isCommandPrompt || (root.appVerified && root.categoryTint === "amber")) return root.amberFg
        return "#FFFFFF"
    }

    readonly property color primaryBtnColor: {
        if (root.isCommandPrompt) return root.amberBtn
        return root.acc.primary
    }
    readonly property color primaryBtnHover: {
        if (root.isCommandPrompt) return root.amberBtnHover
        return root.acc.hover
    }
    readonly property color primaryBtnText: {
        if (root.isCommandPrompt) return root.amberBtnText
        return root.acc.btn_text
    }

    readonly property color fieldBg: root.isDark ? root.pal.bgCanvas : "#FFFFFF"
    readonly property color chipBg: root.isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(26/255, 25/255, 23/255, 0.055)
    readonly property color secondaryBtnBg: root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(26/255, 25/255, 23/255, 0.07)
    readonly property color secondaryBtnHover: root.isDark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(26/255, 25/255, 23/255, 0.11)
    readonly property color detailsBoxBg: root.isDark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(26/255, 25/255, 23/255, 0.055)

    property bool showPassword: false
    property real shakeOffset: 0.0
    property real enterOpacity: 0.0
    property real enterScale: 0.95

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
            enterScale = 0.95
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
        NumberAnimation { target: root; property: "enterScale"; from: 0.95; to: 1.0; duration: 170; easing.type: Easing.OutCubic }
    }

    SequentialAnimation {
        id: shakeAnim
        NumberAnimation { target: root; property: "shakeOffset"; to: -11; duration: 46; easing.type: Easing.OutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 10; duration: 54; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: -7; duration: 50; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 4; duration: 46; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 0; duration: 42; easing.type: Easing.OutQuad }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible
        onActivated: if (typeof bridge !== "undefined") bridge.cancelPrompt()
    }

    Rectangle {
        id: card
        width: root.cardWidth
        height: root.height
        x: root.shakePad + root.shakeOffset
        y: 0
        radius: 20
        opacity: root.enterOpacity
        scale: root.enterScale
        color: root.pal.bgCard
        border.color: root.pal.borderHairline
        border.width: 1
        focus: true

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
                anchors.margins: 26
                spacing: 14

                // ── Centered Squircle Icon + Optional Verified Lock Badge ──
                Item {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 2
                    width: 62
                    height: 60

                    Rectangle {
                        id: squircle
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        width: 56
                        height: 56
                        radius: 16
                        color: root.squircleBg
                        border.color: root.squircleBorder
                        border.width: root.isCommandPrompt ? 1 : 0

                        // Verified app icon (only when bridge.appVerified === true)
                        Image {
                            id: appIconImg
                            anchors.centerIn: parent
                            width: 32
                            height: 32
                            sourceSize: Qt.size(32, 32)
                            fillMode: Image.PreserveAspectFit
                            visible: root.appVerified && !root.isCommandPrompt && status === Image.Ready
                            source: (root.appVerified && typeof bridge !== "undefined" && bridge.appIconName.length > 0)
                                    ? ("image://polkitapp/" + encodeURIComponent(bridge.appIconName))
                                    : ""
                        }

                        // Category / shield / warning SVG icon
                        Image {
                            anchors.centerIn: parent
                            width: 28
                            height: 28
                            sourceSize: Qt.size(28, 28)
                            fillMode: Image.PreserveAspectFit
                            visible: !appIconImg.visible
                            source: "image://polkiticon/"
                                    + (typeof bridge !== "undefined" && bridge.categoryIcon.length > 0
                                       ? bridge.categoryIcon : "polkit-shield-lock")
                                    + "?color=" + encodeURIComponent(root.squircleIconTint)
                        }
                    }

                    // Small lock badge shown ONLY for verified apps
                    Rectangle {
                        visible: root.appVerified && !root.isCommandPrompt
                        width: 22
                        height: 22
                        radius: 11
                        anchors.right: squircle.right
                        anchors.rightMargin: -4
                        anchors.bottom: squircle.bottom
                        anchors.bottomMargin: -3
                        color: root.acc.primary
                        border.color: root.pal.bgCard
                        border.width: 2

                        Image {
                            anchors.centerIn: parent
                            width: 11
                            height: 11
                            sourceSize: Qt.size(11, 11)
                            fillMode: Image.PreserveAspectFit
                            source: "image://polkiticon/system-lock-screen?color=" + encodeURIComponent(root.acc.btn_text)
                        }
                    }
                }

                // ── Centered Heading + Subtitle ──
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        objectName: "headerTitleText"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: typeof bridge !== "undefined" ? bridge.headerTitle : "Authentication required"
                        color: root.pal.textPrimary
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        lineHeight: 1.18
                    }

                    Text {
                        objectName: "subtitleText"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: typeof bridge !== "undefined" ? bridge.subtitle : "Enter your password to allow this."
                        color: root.pal.textSecondary
                        font.pixelSize: 13
                        lineHeight: 1.3
                    }
                }

                // ── User Pill Chip (hidden in command mode where placeholder names user) ──
                Rectangle {
                    visible: !root.isCommandPrompt
                    Layout.alignment: Qt.AlignHCenter
                    height: 30
                    radius: 15
                    color: root.chipBg
                    implicitWidth: userChipRow.implicitWidth + 16

                    RowLayout {
                        id: userChipRow
                        anchors.centerIn: parent
                        spacing: 8

                        Rectangle {
                            width: 22
                            height: 22
                            radius: 11
                            color: root.acc.primary

                            Text {
                                anchors.centerIn: parent
                                text: typeof bridge !== "undefined" ? bridge.userInitial : "U"
                                color: "#FFFFFF"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }

                        Text {
                            text: typeof bridge !== "undefined" ? bridge.userName : "User"
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                    }
                }

                // ── Target User Badge (pkexec to a non-root user) ──
                Rectangle {
                    objectName: "targetUserChip"
                    visible: root.isCommandPrompt && typeof bridge !== "undefined" && bridge.targetUserText.length > 0 && bridge.targetUserText !== "root"
                    Layout.alignment: Qt.AlignHCenter
                    height: 26
                    radius: 13
                    color: root.amberBg
                    border.color: root.amberBorder
                    border.width: 1
                    implicitWidth: targetUserLabel.implicitWidth + 20

                    Text {
                        id: targetUserLabel
                        anchors.centerIn: parent
                        text: "Target user: " + (typeof bridge !== "undefined" ? bridge.targetUserText : "")
                        color: root.amberFg
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                }

                // ── Always-Visible Full Monospace Command Box (pkexec mode, NEVER elided) ──
                Rectangle {
                    objectName: "commandBox"
                    visible: root.isCommandPrompt
                    Layout.fillWidth: true
                    implicitHeight: root.commandMissing
                        ? Math.max(54, missingWarnText.implicitHeight + 22)
                        : Math.min(180, Math.max(44, cmdCol.implicitHeight + 20))
                    radius: 10
                    color: root.commandMissing ? root.amberBg : root.detailsBoxBg
                    border.color: root.commandMissing ? root.amberBorder : root.pal.borderSubtle
                    border.width: 1
                    clip: true

                    Text {
                        id: missingWarnText
                        visible: root.commandMissing
                        anchors.fill: parent
                        anchors.margins: 11
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: "Command could not be read reliably.\nOpen Details below before running."
                        color: root.amberFg
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    Flickable {
                        visible: !root.commandMissing
                        anchors.fill: parent
                        anchors.margins: 10
                        contentWidth: width
                        contentHeight: cmdCol.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        ColumnLayout {
                            id: cmdCol
                            width: parent.width
                            spacing: 6

                            Text {
                                id: cmdText
                                objectName: "commandBoxText"
                                Layout.fillWidth: true
                                text: (typeof bridge !== "undefined") ? bridge.commandText : ""
                                color: root.isDark ? "#E7C582" : "#78350F"
                                font.family: "monospace"
                                font.pixelSize: 12
                                wrapMode: Text.WrapAnywhere
                            }

                            // Explicit per-argument boundaries when argv has multiple tokens.
                            ColumnLayout {
                                visible: typeof bridge !== "undefined" && bridge.commandArgs.length > 1
                                Layout.fillWidth: true
                                spacing: 3

                                Repeater {
                                    model: (typeof bridge !== "undefined") ? bridge.commandArgs : []
                                    delegate: Rectangle {
                                        required property int index
                                        required property string modelData
                                        Layout.fillWidth: true
                                        implicitHeight: argRowText.implicitHeight + 8
                                        radius: 6
                                        color: root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04)

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 7
                                            anchors.rightMargin: 7
                                            spacing: 6

                                            Text {
                                                text: "[" + index + "]"
                                                color: root.pal.textDisabled
                                                font.family: "monospace"
                                                font.pixelSize: 10
                                                Layout.alignment: Qt.AlignTop
                                            }

                                            Text {
                                                id: argRowText
                                                Layout.fillWidth: true
                                                text: modelData.length === 0 ? "(empty)" : modelData
                                                color: modelData.length === 0 ? root.pal.textDisabled : root.pal.textSecondary
                                                font.family: "monospace"
                                                font.pixelSize: 11
                                                wrapMode: Text.WrapAnywhere
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Password Input ──
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        Layout.fillWidth: true
                        height: 44
                        radius: 10
                        color: root.fieldBg
                        border.color: root.hasError
                                      ? root.pal.error
                                      : (passwordField.activeFocus ? root.acc.focus_ring : root.pal.borderHairline)
                        border.width: (root.hasError || passwordField.activeFocus) ? 1.8 : 1.0
                        Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 8
                            spacing: 6

                            TextInput {
                                id: passwordField
                                objectName: "passwordField"
                                focus: true
                                activeFocusOnTab: true
                                KeyNavigation.tab: eyeButton.visible ? eyeButton : (root.detailsOpen ? detailsHeaderItem : detailsToggleItem)
                                KeyNavigation.backtab: root.canSubmit ? allowButton : cancelButton
                                KeyNavigation.down: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                                Layout.fillWidth: true
                                color: root.pal.textPrimary
                                font.pixelSize: 13
                                echoMode: (typeof bridge !== "undefined" && bridge.echoInput) || root.showPassword
                                          ? TextInput.Normal
                                          : TextInput.Password
                                selectByMouse: true
                                verticalAlignment: TextInput.AlignVCenter
                                enabled: typeof bridge === "undefined" || !bridge.busy
                                Keys.onLeftPressed: function(event) {
                                    if (passwordField.text.length === 0) {
                                        cancelButton.forceActiveFocus()
                                        event.accepted = true
                                    } else {
                                        event.accepted = false
                                    }
                                }
                                Keys.onRightPressed: function(event) {
                                    if (passwordField.text.length === 0) {
                                        if (root.canSubmit) allowButton.forceActiveFocus()
                                        else cancelButton.forceActiveFocus()
                                        event.accepted = true
                                    } else {
                                        event.accepted = false
                                    }
                                }
                                Keys.onReturnPressed: {
                                    if (typeof bridge !== "undefined" && root.canSubmit) bridge.submitPassword(passwordField.text)
                                }
                                Keys.onEnterPressed: {
                                    if (typeof bridge !== "undefined" && root.canSubmit) bridge.submitPassword(passwordField.text)
                                }

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: root.isCommandPrompt
                                          ? ("Password for " + (typeof bridge !== "undefined" ? bridge.userName : "User"))
                                          : (typeof bridge !== "undefined" && bridge.promptLabel.length > 0
                                             ? bridge.promptLabel : "Password")
                                    color: root.pal.textDisabled
                                    font.pixelSize: 13
                                    visible: passwordField.text.length === 0
                                }
                            }

                            Rectangle {
                                id: eyeButton
                                objectName: "eyeButton"
                                width: 30
                                height: 28
                                radius: 7
                                activeFocusOnTab: visible
                                KeyNavigation.tab: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                                KeyNavigation.backtab: passwordField
                                KeyNavigation.left: passwordField
                                KeyNavigation.down: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                                color: (eyeMouse.containsMouse || activeFocus) ? root.pal.hoverFill : "transparent"
                                border.color: activeFocus ? root.acc.focus_ring : "transparent"
                                border.width: activeFocus ? 1.5 : 0
                                visible: typeof bridge === "undefined" || !bridge.echoInput

                                Keys.onReturnPressed: root.showPassword = !root.showPassword
                                Keys.onEnterPressed: root.showPassword = !root.showPassword
                                Keys.onSpacePressed: root.showPassword = !root.showPassword

                                Image {
                                    anchors.centerIn: parent
                                    width: 16
                                    height: 16
                                    sourceSize: Qt.size(16, 16)
                                    fillMode: Image.PreserveAspectFit
                                    source: "image://polkiticon/"
                                            + (root.showPassword ? "view-conceal" : "view-reveal")
                                            + "?color=" + encodeURIComponent(root.pal.textSecondary)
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
                        objectName: "errorText"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        visible: text.length > 0
                        text: typeof bridge !== "undefined" ? bridge.errorMessage : ""
                        color: root.pal.error
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        wrapMode: Text.WordWrap
                    }
                }

                // ── Details Toggle (collapsed) ──
                Rectangle {
                    id: detailsToggleItem
                    objectName: "detailsToggle"
                    visible: !root.detailsOpen
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: detailsToggleLabel.implicitWidth + 14
                    implicitHeight: detailsToggleLabel.implicitHeight + 8
                    radius: 6
                    color: (detailsToggleMouse.containsMouse || activeFocus) ? root.pal.hoverFill : "transparent"
                    border.color: activeFocus ? root.acc.focus_ring : "transparent"
                    border.width: activeFocus ? 1.5 : 0
                    activeFocusOnTab: visible
                    KeyNavigation.tab: cancelButton
                    KeyNavigation.backtab: eyeButton.visible ? eyeButton : passwordField
                    KeyNavigation.up: passwordField
                    KeyNavigation.down: cancelButton
                    KeyNavigation.left: cancelButton
                    KeyNavigation.right: root.canSubmit ? allowButton : cancelButton

                    Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.toggleDetails()
                    Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.toggleDetails()
                    Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.toggleDetails()

                    Text {
                        id: detailsToggleLabel
                        anchors.centerIn: parent
                        text: "Details \u25B8"
                        color: (detailsToggleMouse.containsMouse || detailsToggleItem.activeFocus) ? root.pal.textPrimary : root.pal.textSecondary
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: detailsToggleMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof bridge !== "undefined") bridge.toggleDetails()
                    }
                }

                // ── Expanded Details Card (never elided, scrollable if long) ──
                Rectangle {
                    objectName: "detailsCard"
                    visible: root.detailsOpen
                    Layout.fillWidth: true
                    implicitHeight: Math.min(180, detailsInnerCol.implicitHeight + 22)
                    radius: 10
                    color: root.detailsBoxBg
                    border.color: root.pal.borderSubtle
                    border.width: 1
                    clip: true

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 11
                        contentWidth: width
                        contentHeight: detailsInnerCol.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        ColumnLayout {
                            id: detailsInnerCol
                            width: parent.width
                            spacing: 4

                            Rectangle {
                                id: detailsHeaderItem
                                objectName: "detailsHeader"
                                implicitWidth: detailsHeaderLabel.implicitWidth + 10
                                implicitHeight: detailsHeaderLabel.implicitHeight + 6
                                radius: 5
                                color: (detailsHeaderMouse.containsMouse || activeFocus) ? root.pal.hoverFill : "transparent"
                                border.color: activeFocus ? root.acc.focus_ring : "transparent"
                                border.width: activeFocus ? 1.5 : 0
                                activeFocusOnTab: root.detailsOpen
                                KeyNavigation.tab: cancelButton
                                KeyNavigation.backtab: eyeButton.visible ? eyeButton : passwordField
                                KeyNavigation.up: passwordField
                                KeyNavigation.down: cancelButton
                                KeyNavigation.left: cancelButton
                                KeyNavigation.right: root.canSubmit ? allowButton : cancelButton

                                Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.toggleDetails()
                                Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.toggleDetails()
                                Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.toggleDetails()

                                Text {
                                    id: detailsHeaderLabel
                                    anchors.centerIn: parent
                                    text: "Details \u25BE"
                                    color: root.pal.textPrimary
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }

                                MouseArea {
                                    id: detailsHeaderMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (typeof bridge !== "undefined") bridge.toggleDetails()
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                text: "Action: " + (typeof bridge !== "undefined" ? bridge.actionId : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }

                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                text: "App: " + (typeof bridge !== "undefined" ? bridge.appStatusText : "not identified")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.targetPackageText.length > 0
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                text: "Package: " + (typeof bridge !== "undefined" ? bridge.targetPackageText : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.commandText.length > 0 && !root.isCommandPrompt
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                text: "Command: " + (typeof bridge !== "undefined" ? bridge.commandText : "")
                                color: root.pal.textSecondary
                                font.family: "monospace"
                                font.pixelSize: 11
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.programText.length > 0
                                Layout.fillWidth: true
                                wrapMode: Text.WrapAnywhere
                                text: "Program: " + (typeof bridge !== "undefined" ? bridge.programText : "")
                                color: root.pal.textSecondary
                                font.family: "monospace"
                                font.pixelSize: 11
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.commandFailReason.length > 0
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: "Command read warning: " + (typeof bridge !== "undefined" ? bridge.commandFailReason : "")
                                color: root.amberFg
                                font.pixelSize: 11
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.targetUserText.length > 0 && root.isCommandPrompt
                                Layout.fillWidth: true
                                text: "Run as user: " + (typeof bridge !== "undefined" ? bridge.targetUserText : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.callerPidText.length > 0
                                Layout.fillWidth: true
                                text: "PID: " + (typeof bridge !== "undefined" ? bridge.callerPidText : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                            }
                        }
                    }
                }

                // ── 50/50 Bottom Buttons ──
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    spacing: 12

                    Rectangle {
                        id: cancelButton
                        objectName: "cancelButton"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        height: 42
                        radius: 10
                        activeFocusOnTab: true
                        KeyNavigation.tab: root.canSubmit ? allowButton : passwordField
                        KeyNavigation.backtab: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                        KeyNavigation.right: root.canSubmit ? allowButton : cancelButton
                        KeyNavigation.up: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                        color: (cancelMouse.containsMouse || activeFocus) ? root.secondaryBtnHover : root.secondaryBtnBg
                        border.color: activeFocus ? root.acc.focus_ring : (root.isDark ? "transparent" : root.pal.borderSubtle)
                        border.width: activeFocus ? 2 : (root.isDark ? 0 : 1)

                        Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.cancelPrompt()
                        Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.cancelPrompt()
                        Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.cancelPrompt()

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
                            onClicked: if (typeof bridge !== "undefined") bridge.cancelPrompt()
                        }
                    }

                    Rectangle {
                        id: allowButton
                        objectName: "allowButton"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        height: 42
                        radius: 10
                        activeFocusOnTab: root.canSubmit
                        KeyNavigation.tab: passwordField
                        KeyNavigation.backtab: cancelButton
                        KeyNavigation.left: cancelButton
                        KeyNavigation.up: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                        opacity: root.canSubmit ? 1.0 : 0.45
                        color: (authMouse.containsMouse || activeFocus) && root.canSubmit ? root.primaryBtnHover : root.primaryBtnColor
                        border.color: (activeFocus && root.canSubmit) ? root.pal.textPrimary : "transparent"
                        border.width: (activeFocus && root.canSubmit) ? 2 : 0

                        Keys.onReturnPressed: if (typeof bridge !== "undefined" && root.canSubmit) bridge.submitPassword(passwordField.text)
                        Keys.onEnterPressed: if (typeof bridge !== "undefined" && root.canSubmit) bridge.submitPassword(passwordField.text)
                        Keys.onSpacePressed: if (typeof bridge !== "undefined" && root.canSubmit) bridge.submitPassword(passwordField.text)

                        Text {
                            anchors.centerIn: parent
                            text: (typeof bridge !== "undefined" && bridge.busy)
                                  ? "Verifying..."
                                  : (typeof bridge !== "undefined" ? bridge.allowButtonText : "Allow")
                            color: root.primaryBtnText
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: authMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: root.canSubmit
                            cursorShape: root.canSubmit ? Qt.PointingHandCursor : Qt.ForbiddenCursor
                            onClicked: if (typeof bridge !== "undefined" && root.canSubmit) bridge.submitPassword(passwordField.text)
                        }
                    }
                }
            }
        }
    }
}
