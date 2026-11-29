import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property bool modalOpen: false
    readonly property bool isOtherNetwork: targetSsid.length === 0
    opacity: modalOpen ? 1.0 : 0.0
    visible: opacity > 0.01 || modalOpen
    z: 200
    color: Qt.rgba(0, 0, 0, 0.6) // Semi-transparent overlay scrim
    Behavior on opacity {
        NumberAnimation {
            duration: root.modalOpen ? 160 : 110
            easing.type: root.modalOpen ? Easing.OutCubic : Easing.InCubic
        }
    }

    property string targetSsid: ""

    function openModal(ssid) {
        targetSsid = ssid || ""
        ssidInput.text = ""
        passwordInput.text = ""
        modalOpen = true
        console.log("[Qt6-Settings-UI] >>> ACTION: WifiModal.openModal() invoked for SSID: \"" + targetSsid + "\"")
        Qt.callLater(function() {
            if (targetSsid.length === 0) ssidInput.forceActiveFocus()
            else passwordInput.forceActiveFocus()
        })
    }

    function closeModal() {
        console.log("[Qt6-Settings-UI] >>> ACTION: WifiModal.closeModal() invoked — closing modal")
        modalOpen = false
        targetSsid = ""
    }

    Keys.onEscapePressed: if (root.modalOpen) root.closeModal()

    // Full-screen Scrim Blocker (prevents click-through & hover leaks onto rows underneath)
    MouseArea {
        anchors.fill: parent
        visible: root.modalOpen
        enabled: root.modalOpen
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onClicked: root.closeModal()
        onWheel: (wheel) => { wheel.accepted = true }
    }

    // Modal Card (macOS Dialog Sheet)
    Rectangle {
        anchors.centerIn: parent
        width: 390
        height: root.isOtherNetwork ? 274 : 230
        radius: 14
        color: "#28282a"
        border.color: "#20ffffff"
        border.width: 1
        scale: root.modalOpen ? 1.0 : 0.95
        Behavior on scale {
            NumberAnimation {
                duration: root.modalOpen ? 160 : 110
                easing.type: root.modalOpen ? Easing.OutCubic : Easing.InCubic
            }
        }

        // Card Blocker (absorbs clicks/hover inside card so nothing leaks to scrim or underlying page)
        MouseArea {
            anchors.fill: parent
            visible: root.modalOpen
            enabled: root.modalOpen
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onClicked: {}
            onWheel: (wheel) => { wheel.accepted = true }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                spacing: 12
                MacSquircleIcon {
                    iconSize: 34
                    glyphSize: 18
                    iconColor: "#0A84FF"
                    iconId: "wifi"
                }

                ColumnLayout {
                    spacing: 2
                    Text {
                        text: root.isOtherNetwork ? "Join Other Wi-Fi Network" : "Join Wi-Fi Network"
                        color: "#f5f5f7"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        text: root.isOtherNetwork
                              ? "Enter network name and password"
                              : ("Enter password for \"" + root.targetSsid + "\"")
                        color: "#86868b"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            // Network Name (SSID) Field for Hidden / "Other..." Networks
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: 6
                visible: root.isOtherNetwork
                color: "#1c1c1e"
                border.color: ssidInput.activeFocus ? "#0A84FF" : "#1fffffff"
                border.width: 1

                TextInput {
                    id: ssidInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 12
                    color: "#f5f5f7"
                    clip: true
                    selectByMouse: true
                    KeyNavigation.tab: passwordInput

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: "Network Name (SSID)"
                        color: "#86868b"
                        font.pixelSize: 12
                        visible: !ssidInput.text && !ssidInput.activeFocus
                    }
                }
            }

            // Password Field
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: 6
                color: "#1c1c1e"
                border.color: passwordInput.activeFocus ? "#0A84FF" : "#1fffffff"
                border.width: 1

                TextInput {
                    id: passwordInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    font.pixelSize: 12
                    color: "#f5f5f7"
                    echoMode: showPasswordCheck.checked ? TextInput.Normal : TextInput.Password
                    clip: true
                    selectByMouse: true
                    onAccepted: {
                        var finalSsid = root.isOtherNetwork ? ssidInput.text.trim() : root.targetSsid
                        if (finalSsid.length > 0 && (root.isOtherNetwork || text.length > 0)) {
                            bridge.connectWifi(finalSsid, text)
                            root.closeModal()
                        }
                    }

                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        text: root.isOtherNetwork ? "Password (leave blank if open)" : "Password"
                        color: "#86868b"
                        font.pixelSize: 12
                        visible: !passwordInput.text && !passwordInput.activeFocus
                    }
                }
            }

            RowLayout {
                spacing: 8
                Rectangle {
                    width: 14
                    height: 14
                    radius: 3
                    color: showPasswordCheck.checked ? "#007aff" : "#343438"
                    border.color: "#24ffffff"
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "✓"
                        color: "#ffffff"
                        font.pixelSize: 10
                        font.bold: true
                        visible: showPasswordCheck.checked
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
                    color: "#d1d1d6"
                    font.pixelSize: 12
                }
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }

                MacButton {
                    text: "Cancel"
                    onClicked: root.closeModal()
                }

                MacButton {
                    text: "Join"
                    primary: true
                    enabled: (root.isOtherNetwork && ssidInput.text.trim().length > 0) ||
                             (!root.isOtherNetwork && passwordInput.text.length > 0)
                    onClicked: {
                        var finalSsid = root.isOtherNetwork ? ssidInput.text.trim() : root.targetSsid
                        bridge.connectWifi(finalSsid, passwordInput.text)
                        root.closeModal()
                    }
                }
            }
        }
    }
}
