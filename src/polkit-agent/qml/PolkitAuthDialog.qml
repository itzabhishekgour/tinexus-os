// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: root
    readonly property int cardWidth: 400
    readonly property int cardHeight: Math.min(720, Math.max(300, cardCol.implicitHeight + 52))
    readonly property int maxVisibleArgPills: 64
    width: (typeof Screen !== "undefined" && Screen.width > 0) ? Screen.width : 520
    height: (typeof Screen !== "undefined" && Screen.height > 0) ? Screen.height : 640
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
    readonly property var allArgs: (typeof bridge !== "undefined" && bridge.commandArgs) ? bridge.commandArgs : []
    readonly property var visibleArgs: root.allArgs.length > root.maxVisibleArgPills
                                       ? root.allArgs.slice(0, root.maxVisibleArgPills)
                                       : root.allArgs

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

    readonly property color primaryBtnColor: root.isCommandPrompt ? root.amberBtn : root.acc.primary
    readonly property color primaryBtnHover: root.isCommandPrompt ? root.amberBtnHover : root.acc.hover
    readonly property color primaryBtnText: root.isCommandPrompt ? root.amberBtnText : root.acc.btn_text

    readonly property color fieldBg: root.isDark ? root.pal.bgCanvas : "#FFFFFF"
    readonly property color chipBg: root.isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(26/255, 25/255, 23/255, 0.055)
    readonly property color secondaryBtnBg: root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(26/255, 25/255, 23/255, 0.07)
    readonly property color secondaryBtnHover: root.isDark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(26/255, 25/255, 23/255, 0.11)
    readonly property color detailsBoxBg: root.isDark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(26/255, 25/255, 23/255, 0.055)

    property bool showPassword: false
    property real shakeOffset: 0.0
    property real enterOpacity: 0.0
    property real enterScale: 0.95
    property int focusRetryStep: 0

    function isAnyActionFocused() {
        return eyeButton.activeFocus ||
               detailsToggleItem.activeFocus ||
               detailsHeaderItem.activeFocus ||
               cancelButton.activeFocus ||
               allowButton.activeFocus
    }

    function focusPasswordField() {
        if (root.visible && !root.isAnyActionFocused()) {
            passwordField.forceActiveFocus(Qt.ActiveWindowFocusReason)
        }
    }

    function kickInitialFocus() {
        root.focusRetryStep = 0
        passwordField.forceActiveFocus(Qt.ActiveWindowFocusReason)
        focusTimer.restart()
    }

    Timer {
        id: focusTimer
        interval: 60
        repeat: false
        onTriggered: {
            if (!root.visible) return
            if (!root.isAnyActionFocused() && !passwordField.activeFocus) {
                passwordField.forceActiveFocus(Qt.ActiveWindowFocusReason)
            }
            if (root.focusRetryStep < 3) {
                root.focusRetryStep += 1
                focusTimer.interval = root.focusRetryStep === 1 ? 120 : 200
                focusTimer.restart()
            } else {
                focusTimer.interval = 60
            }
        }
    }

    onVisibleChanged: {
        if (visible) {
            showPassword = false
            passwordField.text = ""
            enterAnim.restart()
            root.kickInitialFocus()
        } else {
            enterAnim.stop()
            enterOpacity = 0.0
            enterScale = 0.95
            focusTimer.stop()
        }
    }

    onActiveChanged: {
        if (active && visible) {
            root.kickInitialFocus()
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onClearPasswordInput() {
            passwordField.text = ""
            root.kickInitialFocus()
        }
        function onAuthFailedShake() {
            shakeAnim.restart()
            root.kickInitialFocus()
        }
    }

    ParallelAnimation {
        id: enterAnim
        NumberAnimation { target: root; property: "enterOpacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
        NumberAnimation { target: root; property: "enterScale"; from: 0.95; to: 1.0; duration: 170; easing.type: Easing.OutCubic }
    }

    SequentialAnimation {
        id: shakeAnim
        NumberAnimation { target: root; property: "shakeOffset"; to: -12; duration: 42; easing.type: Easing.OutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 11; duration: 50; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: -8; duration: 48; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 5; duration: 44; easing.type: Easing.InOutQuad }
        NumberAnimation { target: root; property: "shakeOffset"; to: 0; duration: 40; easing.type: Easing.OutQuad }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible
        onActivated: if (typeof bridge !== "undefined") bridge.cancelPrompt()
    }

    // Full-screen modal backdrop: blocks clicks to apps behind & shakes card on outside click.
    Rectangle {
        id: backdrop
        objectName: "polkitBackdrop"
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, root.isDark ? 0.42 : 0.24)
        opacity: root.enterOpacity

        MouseArea {
            objectName: "backdropBlocker"
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: {
                shakeAnim.restart()
                root.focusPasswordField()
            }
        }
    }

    Rectangle {
        id: card
        objectName: "polkitCard"
        width: root.cardWidth
        height: root.cardHeight
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.horizontalCenterOffset: root.shakeOffset
        anchors.verticalCenter: parent.verticalCenter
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
                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    margins: 26
                }
                spacing: 14

                // ── Centered Squircle Icon + Optional Verified Lock Badge ──
                Item {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 2
                    Layout.preferredWidth: 62
                    Layout.preferredHeight: 60

                    Rectangle {
                        id: squircle
                        width: 56
                        height: 56
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        radius: 16
                        color: root.squircleBg
                        border.color: root.squircleBorder
                        border.width: root.isCommandPrompt ? 1 : 0

                        Image {
                            id: appIconImg
                            width: 32
                            height: 32
                            anchors.centerIn: parent
                            sourceSize: Qt.size(32, 32)
                            fillMode: Image.PreserveAspectFit
                            visible: root.appVerified && !root.isCommandPrompt && status === Image.Ready
                            source: (root.appVerified && typeof bridge !== "undefined" && bridge.appIconName.length > 0)
                                    ? ("image://polkitapp/" + encodeURIComponent(bridge.appIconName))
                                    : ""
                        }

                        Image {
                            width: 28
                            height: 28
                            anchors.centerIn: parent
                            sourceSize: Qt.size(28, 28)
                            fillMode: Image.PreserveAspectFit
                            visible: !appIconImg.visible
                            source: "image://polkiticon/"
                                    + (typeof bridge !== "undefined" && bridge.categoryIcon.length > 0
                                       ? bridge.categoryIcon : "polkit-shield-lock")
                                    + "?color=" + encodeURIComponent(root.squircleIconTint)
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 22
                        anchors {
                            right: squircle.right
                            rightMargin: -4
                            bottom: squircle.bottom
                            bottomMargin: -3
                        }
                        visible: root.appVerified && !root.isCommandPrompt
                        radius: 11
                        color: root.acc.primary
                        border.color: root.pal.bgCard
                        border.width: 2

                        Image {
                            width: 11
                            height: 11
                            anchors.centerIn: parent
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
                        text: typeof bridge !== "undefined" ? bridge.headerTitle : "Authentication required"
                        color: root.pal.textPrimary
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        lineHeight: 1.18
                        Layout.fillWidth: true
                    }

                    Text {
                        objectName: "subtitleText"
                        text: typeof bridge !== "undefined" ? bridge.subtitle : "Enter your password to allow this."
                        color: root.pal.textSecondary
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                        lineHeight: 1.3
                        Layout.fillWidth: true
                    }
                }

                // ── User Pill Chip (hidden in command mode where placeholder names user) ──
                Rectangle {
                    visible: !root.isCommandPrompt
                    radius: 15
                    color: root.chipBg
                    implicitWidth: userChipRow.implicitWidth + 16
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredHeight: 30

                    RowLayout {
                        id: userChipRow
                        anchors.centerIn: parent
                        spacing: 8

                        Rectangle {
                            radius: 11
                            color: root.acc.primary
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22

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
                    radius: 13
                    color: root.amberBg
                    border.color: root.amberBorder
                    border.width: 1
                    implicitWidth: targetUserLabel.implicitWidth + 20
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredHeight: 26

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
                    radius: 10
                    color: root.commandMissing ? root.amberBg : root.detailsBoxBg
                    border.color: root.commandMissing ? root.amberBorder : root.pal.borderSubtle
                    border.width: 1
                    clip: true
                    implicitHeight: root.commandMissing
                        ? Math.max(54, missingWarnText.implicitHeight + 22)
                        : Math.min(180, Math.max(44, cmdCol.implicitHeight + 20))
                    Layout.fillWidth: true

                    Text {
                        id: missingWarnText
                        visible: root.commandMissing
                        anchors {
                            fill: parent
                            margins: 11
                        }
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
                        anchors {
                            fill: parent
                            margins: 10
                        }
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
                                text: (typeof bridge !== "undefined") ? bridge.commandText : ""
                                color: root.isDark ? "#E7C582" : "#78350F"
                                font.family: "monospace"
                                font.pixelSize: 12
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }

                            ColumnLayout {
                                visible: root.allArgs.length > 1
                                spacing: 3
                                Layout.fillWidth: true

                                Repeater {
                                    model: root.visibleArgs
                                    delegate: Rectangle {
                                        required property int index
                                        required property string modelData
                                        radius: 6
                                        color: root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04)
                                        implicitHeight: Math.max(24, argRowText.implicitHeight + 8)
                                        Layout.fillWidth: true

                                        RowLayout {
                                            anchors {
                                                fill: parent
                                                leftMargin: 8
                                                rightMargin: 8
                                                topMargin: 4
                                                bottomMargin: 4
                                            }
                                            spacing: 8

                                            Text {
                                                text: "[" + index + "]"
                                                color: root.pal.textDisabled
                                                font.family: "monospace"
                                                font.pixelSize: 11
                                                lineHeight: 1.25
                                                horizontalAlignment: Text.AlignRight
                                                Layout.preferredWidth: root.allArgs.length >= 10 ? 32 : 24
                                                Layout.alignment: Qt.AlignTop
                                            }

                                            Text {
                                                id: argRowText
                                                text: modelData.length === 0 ? "(empty)" : modelData
                                                color: modelData.length === 0 ? root.pal.textDisabled : root.pal.textSecondary
                                                font.family: "monospace"
                                                font.pixelSize: 11
                                                lineHeight: 1.25
                                                wrapMode: Text.WrapAnywhere
                                                Layout.fillWidth: true
                                                Layout.alignment: Qt.AlignTop
                                            }
                                        }
                                    }
                                }

                                Text {
                                    objectName: "argsTruncatedNote"
                                    visible: root.allArgs.length > root.maxVisibleArgPills
                                    text: "+" + (root.allArgs.length - root.maxVisibleArgPills) + " more argument(s) — shown in full above."
                                    color: root.pal.textSecondary
                                    font.pixelSize: 11
                                    font.italic: true
                                    wrapMode: Text.WordWrap
                                    Layout.fillWidth: true
                                }
                            }
                        }
                    }
                }

                // ── Password Input ──
                ColumnLayout {
                    spacing: 6
                    Layout.fillWidth: true

                    Rectangle {
                        radius: 10
                        color: root.fieldBg
                        border.color: root.hasError
                                      ? root.pal.error
                                      : (passwordField.activeFocus ? root.acc.focus_ring : root.pal.borderHairline)
                        border.width: (root.hasError || passwordField.activeFocus) ? 1.8 : 1.0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 44
                        Behavior on border.color { ColorAnimation { duration: 140; easing.type: Easing.OutCubic } }

                        RowLayout {
                            anchors {
                                fill: parent
                                leftMargin: 12
                                rightMargin: 8
                            }
                            spacing: 6

                            TextInput {
                                id: passwordField
                                objectName: "passwordField"
                                focus: true
                                activeFocusOnTab: true
                                color: root.pal.textPrimary
                                font.pixelSize: 13
                                echoMode: (typeof bridge !== "undefined" && bridge.echoInput) || root.showPassword
                                          ? TextInput.Normal
                                          : TextInput.Password
                                selectByMouse: true
                                verticalAlignment: TextInput.AlignVCenter
                                enabled: typeof bridge === "undefined" || !bridge.busy
                                Layout.fillWidth: true

                                KeyNavigation.tab: eyeButton.visible ? eyeButton : (root.detailsOpen ? detailsHeaderItem : detailsToggleItem)
                                KeyNavigation.backtab: root.canSubmit ? allowButton : cancelButton
                                KeyNavigation.down: root.detailsOpen ? detailsHeaderItem : detailsToggleItem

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
                                radius: 7
                                activeFocusOnTab: visible
                                color: (eyeMouse.containsMouse || activeFocus) ? root.pal.hoverFill : "transparent"
                                border.color: activeFocus ? root.acc.focus_ring : "transparent"
                                border.width: activeFocus ? 1.5 : 0
                                visible: typeof bridge === "undefined" || !bridge.echoInput
                                Layout.preferredWidth: 30
                                Layout.preferredHeight: 28

                                KeyNavigation.tab: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                                KeyNavigation.backtab: passwordField
                                KeyNavigation.left: passwordField
                                KeyNavigation.down: root.detailsOpen ? detailsHeaderItem : detailsToggleItem

                                Keys.onReturnPressed: root.showPassword = !root.showPassword
                                Keys.onEnterPressed: root.showPassword = !root.showPassword
                                Keys.onSpacePressed: root.showPassword = !root.showPassword

                                Image {
                                    width: 16
                                    height: 16
                                    anchors.centerIn: parent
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
                        horizontalAlignment: Text.AlignHCenter
                        visible: text.length > 0
                        text: typeof bridge !== "undefined" ? bridge.errorMessage : ""
                        color: root.pal.error
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }

                // ── Details Toggle (collapsed) ──
                Rectangle {
                    id: detailsToggleItem
                    objectName: "detailsToggle"
                    visible: !root.detailsOpen
                    implicitWidth: detailsToggleLabel.implicitWidth + 14
                    implicitHeight: detailsToggleLabel.implicitHeight + 8
                    radius: 6
                    color: (detailsToggleMouse.containsMouse || activeFocus) ? root.pal.hoverFill : "transparent"
                    border.color: activeFocus ? root.acc.focus_ring : "transparent"
                    border.width: activeFocus ? 1.5 : 0
                    activeFocusOnTab: visible
                    Layout.alignment: Qt.AlignHCenter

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
                    implicitHeight: Math.min(180, detailsInnerCol.implicitHeight + 22)
                    radius: 10
                    color: root.detailsBoxBg
                    border.color: root.pal.borderSubtle
                    border.width: 1
                    clip: true
                    Layout.fillWidth: true

                    Flickable {
                        anchors {
                            fill: parent
                            margins: 11
                        }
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
                                text: "Action: " + (typeof bridge !== "undefined" ? bridge.actionId : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }

                            Text {
                                text: "App: " + (typeof bridge !== "undefined" ? bridge.appStatusText : "not identified")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.targetPackageText.length > 0
                                text: "Package: " + (typeof bridge !== "undefined" ? bridge.targetPackageText : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.commandText.length > 0 && !root.isCommandPrompt
                                text: "Command: " + (typeof bridge !== "undefined" ? bridge.commandText : "")
                                color: root.pal.textSecondary
                                font.family: "monospace"
                                font.pixelSize: 11
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.programText.length > 0
                                text: "Program: " + (typeof bridge !== "undefined" ? bridge.programText : "")
                                color: root.pal.textSecondary
                                font.family: "monospace"
                                font.pixelSize: 11
                                wrapMode: Text.WrapAnywhere
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.commandFailReason.length > 0
                                text: "Command read warning: " + (typeof bridge !== "undefined" ? bridge.commandFailReason : "")
                                color: root.amberFg
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.targetUserText.length > 0 && root.isCommandPrompt
                                text: "Run as user: " + (typeof bridge !== "undefined" ? bridge.targetUserText : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                Layout.fillWidth: true
                            }

                            Text {
                                visible: typeof bridge !== "undefined" && bridge.callerPidText.length > 0
                                text: "PID: " + (typeof bridge !== "undefined" ? bridge.callerPidText : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                Layout.fillWidth: true
                            }
                        }
                    }
                }

                // ── 50/50 Bottom Buttons ──
                RowLayout {
                    spacing: 12
                    Layout.fillWidth: true
                    Layout.topMargin: 2

                    Rectangle {
                        id: cancelButton
                        objectName: "cancelButton"
                        radius: 10
                        activeFocusOnTab: true
                        color: (cancelMouse.containsMouse || activeFocus) ? root.secondaryBtnHover : root.secondaryBtnBg
                        border.color: activeFocus ? root.acc.focus_ring : (root.isDark ? "transparent" : root.pal.borderSubtle)
                        border.width: activeFocus ? 2 : (root.isDark ? 0 : 1)
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 42

                        KeyNavigation.tab: root.canSubmit ? allowButton : passwordField
                        KeyNavigation.backtab: root.detailsOpen ? detailsHeaderItem : detailsToggleItem
                        KeyNavigation.up: root.detailsOpen ? detailsHeaderItem : detailsToggleItem

                        Keys.onLeftPressed: function(event) { event.accepted = true }
                        Keys.onRightPressed: function(event) {
                            if (root.canSubmit) {
                                allowButton.forceActiveFocus()
                            }
                            event.accepted = true
                        }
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
                        radius: 10
                        activeFocusOnTab: root.canSubmit
                        opacity: root.canSubmit ? 1.0 : 0.45
                        color: (authMouse.containsMouse || activeFocus) && root.canSubmit ? root.primaryBtnHover : root.primaryBtnColor
                        border.color: (activeFocus && root.canSubmit) ? root.pal.textPrimary : "transparent"
                        border.width: (activeFocus && root.canSubmit) ? 2 : 0
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 42

                        KeyNavigation.tab: passwordField
                        KeyNavigation.backtab: cancelButton
                        KeyNavigation.up: root.detailsOpen ? detailsHeaderItem : detailsToggleItem

                        Keys.onLeftPressed: function(event) {
                            cancelButton.forceActiveFocus()
                            event.accepted = true
                        }
                        Keys.onRightPressed: function(event) { event.accepted = true }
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
