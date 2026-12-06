// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    objectName: "usersPage"
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property var allUsers: (typeof bridge !== "undefined" && bridge.systemUsers) ? bridge.systemUsers : []
    readonly property string signedInUser: (typeof bridge !== "undefined" && bridge.currentUserName) ? bridge.currentUserName : ""

    readonly property var currentAccount: {
        for (var i = 0; i < allUsers.length; i++) {
            if (allUsers[i].isCurrent) return allUsers[i]
        }
        return allUsers.length > 0 ? allUsers[0] : null
    }
    readonly property var otherAccounts: {
        var out = []
        for (var i = 0; i < allUsers.length; i++) {
            if (!allUsers[i].isCurrent) out.push(allUsers[i])
        }
        return out
    }

    // Modal states
    property string pwTargetUser: ""
    property string pwTargetRealName: ""
    property bool pwIsSelf: false
    property string editTargetUser: ""
    property bool editTargetIsCurrent: false
    property bool editTargetAdmin: false
    property string deleteTargetUser: ""
    property string deleteTargetName: ""
    property bool usernameManuallyEdited: false

    function suggestUsername(fullName) {
        return fullName.toLowerCase().replace(/[^a-z0-9_-]/g, "").slice(0, 24)
    }

    function openAddUserModal() {
        newFullNameInput.text = ""
        newUsernameInput.text = ""
        newPasswordInput.text = ""
        newConfirmPwInput.text = ""
        newAdminSwitch.checked = false
        showCreatePw.checked = false
        usernameManuallyEdited = false
        addUserPopup.open()
        Qt.callLater(function() { newFullNameInput.forceActiveFocus() })
    }

    function openPasswordModal(userObj) {
        if (!userObj) return
        pwTargetUser = userObj.username
        pwTargetRealName = userObj.realName || userObj.username
        pwIsSelf = Boolean(userObj.isCurrent)
        curPwInput.text = ""
        newPwInput.text = ""
        confirmNewPwInput.text = ""
        showChangePw.checked = false
        changePwPopup.open()
        Qt.callLater(function() {
            if (root.pwIsSelf) curPwInput.forceActiveFocus()
            else newPwInput.forceActiveFocus()
        })
    }

    function openEditUserModal(userObj) {
        if (!userObj) return
        editTargetUser = userObj.username
        editTargetIsCurrent = Boolean(userObj.isCurrent)
        editTargetAdmin = Boolean(userObj.isAdmin)
        editRealNameInput.text = userObj.realName || userObj.username
        editAdminSwitch.checked = Boolean(userObj.isAdmin)
        editUserPopup.open()
        Qt.callLater(function() { editRealNameInput.forceActiveFocus() })
    }

    function openDeleteModal(userObj) {
        if (!userObj || userObj.isCurrent) return
        deleteTargetUser = userObj.username
        deleteTargetName = userObj.realName || userObj.username
        deleteConfirmPopup.open()
    }

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── Section 1: Signed-In Account ───────────────────────────────────
        Text {
            text: "Signed-In Account"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: curUserCol.implicitHeight

            ColumnLayout {
                id: curUserCol
                anchors.fill: parent
                spacing: 0

                Item {
                    Layout.fillWidth: true
                    height: Math.round(72 * Math.max(1.0, Theme.fontScale * 0.94))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Rectangle {
                            width: 44
                            height: 44
                            radius: 22
                            color: root.acc.primary

                            Text {
                                anchors.centerIn: parent
                                text: root.currentAccount ? (root.currentAccount.initials || "U") : "U"
                                color: root.acc.btn_text
                                font.pixelSize: Theme.sp(15)
                                font.weight: Font.Bold
                            }
                        }

                        ColumnLayout {
                            spacing: 2
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120

                            RowLayout {
                                spacing: 8
                                Layout.fillWidth: true

                                Text {
                                    text: root.currentAccount ? (root.currentAccount.realName || root.currentAccount.username) : "Local User"
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(14)
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    visible: root.currentAccount && Boolean(root.currentAccount.isAdmin)
                                    height: 19
                                    width: roleTxt.implicitWidth + 12
                                    radius: 9.5
                                    color: root.acc.selected_tint
                                    border.color: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.35)
                                    border.width: 1

                                    Text {
                                        id: roleTxt
                                        anchors.centerIn: parent
                                        text: "Admin"
                                        color: root.acc.primary
                                        font.pixelSize: Theme.sp(10)
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }

                            Text {
                                text: root.currentAccount
                                      ? ("@" + root.currentAccount.username + " · UID " + root.currentAccount.uid)
                                      : "No active session account"
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        TinexusButton {
                            text: "Edit Name"
                            enabled: root.currentAccount !== null
                            onClicked: root.openEditUserModal(root.currentAccount)
                        }

                        TinexusButton {
                            text: "Password"
                            iconName: "changes-prevent-symbolic"
                            enabled: root.currentAccount !== null
                            onClicked: root.openPasswordModal(root.currentAccount)
                        }
                    }
                }
            }
        }

        // ── Section 2: Other Accounts ──────────────────────────────────────
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 2
            Layout.topMargin: 4

            Text {
                text: "Other Accounts"
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(12)
                font.weight: Font.DemiBold
                Layout.fillWidth: true
            }

            TinexusButton {
                text: "Add Account..."
                primary: true
                onClicked: root.openAddUserModal()
            }
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: otherUsersCol.implicitHeight

            ColumnLayout {
                id: otherUsersCol
                anchors.fill: parent
                spacing: 0

                Text {
                    visible: root.otherAccounts.length === 0
                    text: "No additional local accounts. Click Add Account to create another user."
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    Layout.margins: 16
                }

                Repeater {
                    model: root.otherAccounts

                    delegate: Item {
                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        height: Math.round(58 * Math.max(1.0, Theme.fontScale * 0.94))

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 12
                            spacing: 12

                            Rectangle {
                                width: 34
                                height: 34
                                radius: 17
                                color: root.pal.bgSidebar
                                border.color: root.pal.borderHairline
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.initials || "U"
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(12)
                                    font.weight: Font.DemiBold
                                }
                            }

                            ColumnLayout {
                                spacing: 1
                                Layout.fillWidth: true
                                Layout.minimumWidth: 100

                                Text {
                                    text: modelData.realName || modelData.username
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(13)
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: "@" + modelData.username + " · " + (modelData.isAdmin ? "Admin" : "Standard")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            TinexusButton {
                                text: "Manage"
                                onClicked: root.openEditUserModal(modelData)
                            }

                            TinexusButton {
                                text: "Password"
                                onClicked: root.openPasswordModal(modelData)
                            }

                            TinexusButton {
                                text: "Delete"
                                iconName: "window-close-symbolic"
                                destructive: true
                                onClicked: root.openDeleteModal(modelData)
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 62
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: root.pal.borderSubtle
                            visible: index < root.otherAccounts.length - 1
                        }
                    }
                }
            }
        }

        Item { height: 14 }
    }

    // ── Modal 1: Add Account ───────────────────────────────────────────────
    Popup {
        id: addUserPopup
        anchors.centerIn: Overlay.overlay
        width: Math.min(410, Math.max(300, root.width - 40))
        height: addModalCol.implicitHeight + 36
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, root.isDark ? 0.56 : 0.34) }
        background: Rectangle {
            color: root.pal.bgCard
            radius: 14
            border.color: root.pal.borderHairline
            border.width: 1
        }

        readonly property bool pwValid: newPasswordInput.text.length >= 4 && newPasswordInput.text === newConfirmPwInput.text
        readonly property bool formValid: newUsernameInput.text.trim().length > 0 && pwValid

        contentItem: ColumnLayout {
            id: addModalCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: "New Local Account"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(15)
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Rectangle {
                    width: 24; height: 24; radius: 12
                    color: addCloseArea.containsMouse ? root.pal.hoverFill : "transparent"
                    Image {
                        width: 11; height: 11; anchors.centerIn: parent
                        sourceSize: Qt.size(11, 11)
                        source: "image://tinexus/window-close-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                    }
                    MouseArea {
                        id: addCloseArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: addUserPopup.close()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: newFullNameInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: newFullNameInput.activeFocus ? 2 : 1
                TextInput {
                    id: newFullNameInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    onTextChanged: {
                        if (!root.usernameManuallyEdited) {
                            newUsernameInput.text = root.suggestUsername(text)
                        }
                    }
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "Full Name (e.g. Alex Morgan)"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !newFullNameInput.text && !newFullNameInput.activeFocus
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: newUsernameInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: newUsernameInput.activeFocus ? 2 : 1
                TextInput {
                    id: newUsernameInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    onTextEdited: root.usernameManuallyEdited = true
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "Account Username (lowercase)"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !newUsernameInput.text && !newUsernameInput.activeFocus
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: newPasswordInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: newPasswordInput.activeFocus ? 2 : 1
                TextInput {
                    id: newPasswordInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 34
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    echoMode: showCreatePw.checked ? TextInput.Normal : TextInput.Password
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "Password (min 4 characters)"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !newPasswordInput.text && !newPasswordInput.activeFocus
                    }
                }
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: 6; color: "transparent"
                    Image {
                        width: 14; height: 14; anchors.centerIn: parent; sourceSize: Qt.size(14, 14)
                        source: "image://tinexus/" + (showCreatePw.checked ? "view-conceal-symbolic" : "view-reveal-symbolic") + "?color=" + encodeURIComponent(root.pal.textSecondary)
                    }
                    MouseArea {
                        id: showCreatePw; property bool checked: false
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: checked = !checked
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: newConfirmPwInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: newConfirmPwInput.activeFocus ? 2 : 1
                TextInput {
                    id: newConfirmPwInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    echoMode: showCreatePw.checked ? TextInput.Normal : TextInput.Password
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "Confirm Password"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !newConfirmPwInput.text && !newConfirmPwInput.activeFocus
                    }
                }
            }

            Text {
                visible: newConfirmPwInput.text.length > 0 && newPasswordInput.text !== newConfirmPwInput.text
                text: "Passwords do not match"
                color: root.pal.error
                font.pixelSize: Theme.sp(11)
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 2
                Text {
                    text: "Allow user to administer this computer"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(12)
                    Layout.fillWidth: true
                }
                TinexusSwitch { id: newAdminSwitch; checked: false }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8
                Item { Layout.fillWidth: true }
                TinexusButton { text: "Cancel"; onClicked: addUserPopup.close() }
                TinexusButton {
                    text: "Create Account"
                    primary: true
                    enabled: addUserPopup.formValid
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.createUser(newUsernameInput.text, newFullNameInput.text, newPasswordInput.text, newAdminSwitch.checked)
                        }
                        addUserPopup.close()
                    }
                }
            }
        }
    }

    // ── Modal 2: Change Password ───────────────────────────────────────────
    Popup {
        id: changePwPopup
        anchors.centerIn: Overlay.overlay
        width: Math.min(400, Math.max(300, root.width - 40))
        height: pwModalCol.implicitHeight + 36
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, root.isDark ? 0.56 : 0.34) }
        background: Rectangle {
            color: root.pal.bgCard; radius: 14
            border.color: root.pal.borderHairline; border.width: 1
        }

        readonly property bool canSubmit: newPwInput.text.length >= 4 && newPwInput.text === confirmNewPwInput.text

        contentItem: ColumnLayout {
            id: pwModalCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            Text {
                text: "Change Password — @" + root.pwTargetUser
                color: root.pal.textPrimary
                font.pixelSize: Theme.sp(14)
                font.weight: Font.DemiBold
                Layout.fillWidth: true
                elide: Text.ElideRight
            }

            Text {
                text: root.pwIsSelf
                      ? "Verify your current password and enter a new one."
                      : "Administrator permission will be requested to reset this password."
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(11)
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            Rectangle {
                visible: root.pwIsSelf
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: curPwInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: curPwInput.activeFocus ? 2 : 1
                TextInput {
                    id: curPwInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    echoMode: showChangePw.checked ? TextInput.Normal : TextInput.Password
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "Current Password"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !curPwInput.text && !curPwInput.activeFocus
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: newPwInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: newPwInput.activeFocus ? 2 : 1
                TextInput {
                    id: newPwInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 34
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    echoMode: showChangePw.checked ? TextInput.Normal : TextInput.Password
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "New Password (min 4 characters)"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !newPwInput.text && !newPwInput.activeFocus
                    }
                }
                Rectangle {
                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: 6; color: "transparent"
                    Image {
                        width: 14; height: 14; anchors.centerIn: parent; sourceSize: Qt.size(14, 14)
                        source: "image://tinexus/" + (showChangePw.checked ? "view-conceal-symbolic" : "view-reveal-symbolic") + "?color=" + encodeURIComponent(root.pal.textSecondary)
                    }
                    MouseArea {
                        id: showChangePw; property bool checked: false
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: checked = !checked
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: confirmNewPwInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: confirmNewPwInput.activeFocus ? 2 : 1
                TextInput {
                    id: confirmNewPwInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                    echoMode: showChangePw.checked ? TextInput.Normal : TextInput.Password
                    Text {
                        anchors.fill: parent; verticalAlignment: TextInput.AlignVCenter
                        text: "Confirm New Password"
                        color: root.pal.textSecondary; font.pixelSize: Theme.sp(12)
                        visible: !confirmNewPwInput.text && !confirmNewPwInput.activeFocus
                    }
                }
            }

            Text {
                visible: confirmNewPwInput.text.length > 0 && newPwInput.text !== confirmNewPwInput.text
                text: "Passwords do not match"
                color: root.pal.error
                font.pixelSize: Theme.sp(11)
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8
                Item { Layout.fillWidth: true }
                TinexusButton { text: "Cancel"; onClicked: changePwPopup.close() }
                TinexusButton {
                    text: "Save Password"
                    primary: true
                    enabled: changePwPopup.canSubmit
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.changeUserPassword(root.pwTargetUser, root.pwIsSelf ? curPwInput.text : "", newPwInput.text)
                        }
                        curPwInput.text = ""
                        newPwInput.text = ""
                        confirmNewPwInput.text = ""
                        changePwPopup.close()
                    }
                }
            }
        }
    }

    // ── Modal 3: Edit Display Name / Admin Role ────────────────────────────
    Popup {
        id: editUserPopup
        anchors.centerIn: Overlay.overlay
        width: Math.min(390, Math.max(290, root.width - 40))
        height: editModalCol.implicitHeight + 36
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, root.isDark ? 0.56 : 0.34) }
        background: Rectangle {
            color: root.pal.bgCard; radius: 14
            border.color: root.pal.borderHairline; border.width: 1
        }

        contentItem: ColumnLayout {
            id: editModalCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            Text {
                text: "Account Settings — @" + root.editTargetUser
                color: root.pal.textPrimary
                font.pixelSize: Theme.sp(14)
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Rectangle {
                Layout.fillWidth: true; height: 34; radius: 7
                color: root.pal.inputBg
                border.color: editRealNameInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: editRealNameInput.activeFocus ? 2 : 1
                TextInput {
                    id: editRealNameInput
                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12); color: root.pal.textPrimary; clip: true
                }
            }

            RowLayout {
                visible: !root.editTargetIsCurrent && root.editTargetUser !== "root"
                Layout.fillWidth: true
                Text {
                    text: "Administrator privileges (sudo)"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(12)
                    Layout.fillWidth: true
                }
                TinexusSwitch { id: editAdminSwitch }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                TinexusButton { text: "Cancel"; onClicked: editUserPopup.close() }
                TinexusButton {
                    text: "Save"
                    primary: true
                    enabled: editRealNameInput.text.trim().length > 0
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.setUserFullName(root.editTargetUser, editRealNameInput.text.trim())
                            if (!root.editTargetIsCurrent && root.editTargetUser !== "root" && editAdminSwitch.checked !== root.editTargetAdmin) {
                                bridge.setUserAdmin(root.editTargetUser, editAdminSwitch.checked)
                            }
                        }
                        editUserPopup.close()
                    }
                }
            }
        }
    }

    // ── Modal 4: Confirm Delete Account ────────────────────────────────────
    Popup {
        id: deleteConfirmPopup
        anchors.centerIn: Overlay.overlay
        width: Math.min(380, Math.max(290, root.width - 40))
        height: delModalCol.implicitHeight + 36
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, root.isDark ? 0.56 : 0.34) }
        background: Rectangle {
            color: root.pal.bgCard; radius: 14
            border.color: root.pal.borderHairline; border.width: 1
        }

        contentItem: ColumnLayout {
            id: delModalCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: "Delete Account \"" + root.deleteTargetName + "\"?"
                color: root.pal.textPrimary
                font.pixelSize: Theme.sp(14)
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: "This will permanently remove @" + root.deleteTargetUser + " and its home directory files."
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(12)
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 6
                spacing: 10
                TinexusButton { text: "Cancel"; onClicked: deleteConfirmPopup.close() }
                TinexusButton {
                    text: "Delete Account"
                    destructive: true
                    iconName: "window-close-symbolic"
                    onClicked: {
                        if (typeof bridge !== "undefined") bridge.deleteUser(root.deleteTargetUser)
                        deleteConfirmPopup.close()
                    }
                }
            }
        }
    }
}
