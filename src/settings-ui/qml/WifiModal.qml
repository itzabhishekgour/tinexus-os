// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

BaseModal {
    id: root
    property bool modalOpen: false
    readonly property bool isOtherNetwork: targetSsid.length === 0
    property string targetSsid: ""

    open: modalOpen
    z: 200
    scrimOpacity: root.darkMode ? 0.62 : 0.36
    cardWidth: Math.min(390, Math.max(300, width - 40))
    cardHeight: modalCol.implicitHeight + 40
    initialFocusItem: isOtherNetwork ? ssidInput : passwordInput
    onCloseRequested: root.closeModal()

    function openModal(ssid) {
        targetSsid = ssid || ""
        ssidInput.text = ""
        passwordInput.text = ""
        showPasswordCheck.checked = false
        modalOpen = true
        console.log("[Qt6-Settings-UI] >>> ACTION: WifiModal.openModal() invoked for SSID: \"" + targetSsid + "\"")
    }

    function closeModal() {
        console.log("[Qt6-Settings-UI] >>> ACTION: WifiModal.closeModal() invoked — closing modal")
        modalOpen = false
        targetSsid = ""
        ssidInput.text = ""
        passwordInput.text = ""
        showPasswordCheck.checked = false
    }

    ColumnLayout {
        id: modalCol
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    width: 36
                    height: 36
                    radius: 10
                    color: root.acc.selected_tint
                    border.color: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.35)
                    border.width: 1

                    Image {
                        width: 19
                        height: 19
                        anchors.centerIn: parent
                        sourceSize: Qt.size(19, 19)
                        fillMode: Image.PreserveAspectFit
                        source: "image://tinexus/network-wireless-signal-excellent-symbolic?color=" + encodeURIComponent(root.acc.primary)
                    }
                }

                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true

                    Text {
                        text: root.isOtherNetwork ? "Join Other Wi-Fi Network" : "Join Wi-Fi Network"
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(14)
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: root.isOtherNetwork
                              ? "Enter network name and security key"
                              : ("Enter password for \"" + root.targetSsid + "\"")
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Rectangle {
                    width: 24
                    height: 24
                    radius: 12
                    color: closeBtnArea.containsMouse ? root.pal.hoverFill : "transparent"
                    Layout.alignment: Qt.AlignTop

                    Image {
                        width: 11
                        height: 11
                        anchors.centerIn: parent
                        sourceSize: Qt.size(11, 11)
                        fillMode: Image.PreserveAspectFit
                        source: "image://tinexus/window-close-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                    }

                    MouseArea {
                        id: closeBtnArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeModal()
                    }
                }
            }

            // Network Name (SSID) Field for Hidden / "Other..." Networks
            Rectangle {
                Layout.fillWidth: true
                height: 34
                radius: 7
                visible: root.isOtherNetwork
                color: root.pal.inputBg
                border.color: ssidInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: ssidInput.activeFocus ? 2 : 1

                TextInput {
                    id: ssidInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12)
                    color: root.pal.textPrimary
                    clip: true
                    selectByMouse: true
                    KeyNavigation.tab: passwordInput

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: "Network Name (SSID)"
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        visible: !ssidInput.text && !ssidInput.activeFocus
                    }
                }
            }

            // Password Field
            Rectangle {
                Layout.fillWidth: true
                height: 34
                radius: 7
                color: root.pal.inputBg
                border.color: passwordInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: passwordInput.activeFocus ? 2 : 1

                TextInput {
                    id: passwordInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: Theme.sp(12)
                    color: root.pal.textPrimary
                    echoMode: showPasswordCheck.checked ? TextInput.Normal : TextInput.Password
                    clip: true
                    selectByMouse: true
                    onAccepted: {
                        var finalSsid = root.isOtherNetwork ? ssidInput.text.trim() : root.targetSsid
                        if (finalSsid.length > 0 && (root.isOtherNetwork || text.length > 0)) {
                            if (typeof bridge !== "undefined") bridge.connectWifi(finalSsid, text)
                            root.closeModal()
                        }
                    }

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: root.isOtherNetwork ? "Password (leave blank if open)" : "Password"
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        visible: !passwordInput.text && !passwordInput.activeFocus
                    }
                }
            }

            RowLayout {
                spacing: 8

                Rectangle {
                    width: 16
                    height: 16
                    radius: 4
                    color: showPasswordCheck.checked ? root.acc.primary : root.pal.bgSidebar
                    border.color: showPasswordCheck.checked ? root.acc.primary : root.pal.borderHairline
                    border.width: 1

                    Image {
                        width: 11
                        height: 11
                        anchors.centerIn: parent
                        sourceSize: Qt.size(11, 11)
                        fillMode: Image.PreserveAspectFit
                        visible: showPasswordCheck.checked
                        source: "image://tinexus/emblem-ok-symbolic?color=" + encodeURIComponent(root.acc.btn_text)
                    }

                    MouseArea {
                        id: showPasswordCheck
                        property bool checked: false
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: checked = !checked
                    }
                }

                Text {
                    text: "Show password"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(12)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 2
                spacing: 8

                Item { Layout.fillWidth: true }

                TinexusButton {
                    text: "Cancel"
                    onClicked: root.closeModal()
                }

                TinexusButton {
                    text: "Join"
                    primary: true
                    enabled: (root.isOtherNetwork && ssidInput.text.trim().length > 0) ||
                             (!root.isOtherNetwork && passwordInput.text.length > 0)
                    onClicked: {
                        var finalSsid = root.isOtherNetwork ? ssidInput.text.trim() : root.targetSsid
                        if (typeof bridge !== "undefined") bridge.connectWifi(finalSsid, passwordInput.text)
                        root.closeModal()
                    }
                }
            }
        }
    }
