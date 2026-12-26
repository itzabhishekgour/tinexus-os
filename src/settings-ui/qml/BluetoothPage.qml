// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    objectName: "bluetoothPage"
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool curAvail: (typeof bridge !== "undefined") ? bridge.bluetoothAvailable : false
    readonly property bool curEnabled: (typeof bridge !== "undefined") ? bridge.bluetoothEnabled : false
    readonly property bool curDiscoverable: (typeof bridge !== "undefined") ? bridge.bluetoothDiscoverable : false
    readonly property bool curScanning: (typeof bridge !== "undefined") ? bridge.bluetoothScanning : false
    readonly property string curAdapterName: (typeof bridge !== "undefined" && bridge.bluetoothAdapterName) ? bridge.bluetoothAdapterName : "Bluetooth Adapter"
    readonly property string curConnectingAddr: (typeof bridge !== "undefined" && bridge.bluetoothConnectingAddress) ? bridge.bluetoothConnectingAddress : ""
    readonly property string curErrMsg: (typeof bridge !== "undefined" && bridge.bluetoothErrorMessage) ? bridge.bluetoothErrorMessage : ""
    readonly property var allDevices: (typeof bridge !== "undefined" && bridge.bluetoothDevices) ? bridge.bluetoothDevices : []

    readonly property bool curPromptOpen: (typeof bridge !== "undefined") ? bridge.bluetoothPairPromptOpen : false
    readonly property string curPromptDevice: (typeof bridge !== "undefined" && bridge.bluetoothPairDeviceName) ? bridge.bluetoothPairDeviceName : ""
    readonly property string curPromptMode: (typeof bridge !== "undefined" && bridge.bluetoothPairMode) ? bridge.bluetoothPairMode : ""
    readonly property string curPromptCode: (typeof bridge !== "undefined" && bridge.bluetoothPairCode) ? bridge.bluetoothPairCode : ""

    readonly property var myDevices: {
        var out = []
        for (var i = 0; i < allDevices.length; i++) {
            if (allDevices[i].paired || allDevices[i].connected) out.push(allDevices[i])
        }
        return out
    }
    readonly property var nearbyDevices: {
        var out = []
        for (var i = 0; i < allDevices.length; i++) {
            if (!allDevices[i].paired && !allDevices[i].connected) out.push(allDevices[i])
        }
        return out
    }

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── Master Bluetooth Banner Card ───────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: masterCol.implicitHeight

            ColumnLayout {
                id: masterCol
                anchors.fill: parent
                spacing: 0

                Item {
                    Layout.fillWidth: true
                    height: Math.round(64 * Math.max(1.0, Theme.fontScale * 0.94))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Rectangle {
                            width: 36
                            height: 36
                            radius: 10
                            readonly property color iconTint: (root.curAvail && root.curEnabled) ? root.acc.primary : root.pal.textSecondary
                            color: Qt.rgba(iconTint.r, iconTint.g, iconTint.b, root.isDark ? 0.16 : 0.12)
                            border.color: Qt.rgba(iconTint.r, iconTint.g, iconTint.b, 0.35)
                            border.width: 1

                            Image {
                                width: 19
                                height: 19
                                anchors.centerIn: parent
                                sourceSize: Qt.size(19, 19)
                                fillMode: Image.PreserveAspectFit
                                source: "image://tinexus/"
                                        + ((root.curAvail && root.curEnabled) ? "bluetooth-symbolic" : "bluetooth-disabled-symbolic")
                                        + "?color=" + encodeURIComponent((root.curAvail && root.curEnabled) ? root.acc.primary : root.pal.textSecondary)
                            }
                        }

                        ColumnLayout {
                            spacing: 2
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120

                            Text {
                                text: "Bluetooth"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: !root.curAvail
                                      ? "No Bluetooth adapter detected"
                                      : (root.curEnabled
                                         ? ("Active as \"" + root.curAdapterName + "\"")
                                         : "Turn on Bluetooth to pair and connect devices")
                                textFormat: Text.PlainText
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        TinexusSwitch {
                            checked: root.curEnabled
                            enabled: root.curAvail
                            onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setBluetoothEnabled(val) }
                        }
                    }
                }

                // Discoverable toggle row when adapter is powered on
                Rectangle {
                    visible: root.curAvail && root.curEnabled
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    height: 1
                    color: root.pal.borderSubtle
                }

                TinexusSettingRow {
                    visible: root.curAvail && root.curEnabled
                    title: "Discoverable to Nearby Devices"
                    subtitle: "Allow phones and other devices to find this computer"
                    showSeparator: false

                    TinexusSwitch {
                        checked: root.curDiscoverable
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setBluetoothDiscoverable(val) }
                    }
                }
            }
        }

        // ── Unavailable Adapter Empty Card ─────────────────────────────────
        TinexusCard {
            visible: !root.curAvail
            Layout.fillWidth: true
            implicitHeight: noBtCol.implicitHeight + 36

            ColumnLayout {
                id: noBtCol
                anchors.centerIn: parent
                width: parent.width - 32
                spacing: 8

                Image {
                    width: 28
                    height: 28
                    sourceSize: Qt.size(28, 28)
                    Layout.alignment: Qt.AlignHCenter
                    fillMode: Image.PreserveAspectFit
                    source: "image://tinexus/bluetooth-disabled-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                }

                Text {
                    text: "No Bluetooth Hardware Available"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(13)
                    font.weight: Font.Medium
                    Layout.alignment: Qt.AlignHCenter
                }

                Text {
                    text: "Connect a Bluetooth adapter or enable onboard Bluetooth in firmware settings."
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(11)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                TinexusButton {
                    text: "Refresh"
                    iconName: "view-refresh-symbolic"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 2
                    onClicked: if (typeof bridge !== "undefined") bridge.refreshBluetoothDevices()
                }
            }
        }

        // ── Error Diagnostics Banner ───────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            visible: root.curErrMsg.length > 0
            implicitHeight: errRow.implicitHeight + 20

            RowLayout {
                id: errRow
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10

                Image {
                    width: 16
                    height: 16
                    sourceSize: Qt.size(16, 16)
                    fillMode: Image.PreserveAspectFit
                    Layout.alignment: Qt.AlignTop
                    source: "image://tinexus/dialog-warning-symbolic?color=" + encodeURIComponent(root.pal.error)
                }

                Text {
                    text: root.curErrMsg
                    textFormat: Text.PlainText
                    color: root.pal.error
                    font.pixelSize: Theme.sp(11)
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }
        }

        // ── Section 1: My Devices (Paired / Connected) ─────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: root.curAvail && root.curEnabled

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                Layout.rightMargin: 2

                Text {
                    text: "My Devices"
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                }

                Item { Layout.fillWidth: true }

                TinexusButton {
                    text: "Refresh"
                    iconName: "view-refresh-symbolic"
                    onClicked: if (typeof bridge !== "undefined") bridge.refreshBluetoothDevices()
                }
            }

            TinexusCard {
                Layout.fillWidth: true
                implicitHeight: myDevCol.implicitHeight

                ColumnLayout {
                    id: myDevCol
                    anchors.fill: parent
                    spacing: 0

                    Text {
                        visible: root.myDevices.length === 0
                        text: "No paired Bluetooth devices yet."
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        Layout.margins: 16
                    }

                    Repeater {
                        model: root.myDevices

                        delegate: Item {
                            required property var modelData
                            required property int index
                            readonly property bool isConnecting: root.curConnectingAddr === modelData.address
                            readonly property bool isConnected: Boolean(modelData.connected)
                            readonly property color iconTint: isConnected ? root.pal.success : root.acc.primary

                            Layout.fillWidth: true
                            height: Math.round(52 * Math.max(1.0, Theme.fontScale * 0.94))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 12
                                spacing: 12

                                Rectangle {
                                    width: 30
                                    height: 30
                                    radius: 8
                                    color: Qt.rgba(iconTint.r, iconTint.g, iconTint.b, root.isDark ? 0.16 : 0.12)

                                    Image {
                                        width: 16
                                        height: 16
                                        anchors.centerIn: parent
                                        sourceSize: Qt.size(16, 16)
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://tinexus/"
                                                + (modelData.iconName || "bluetooth-symbolic")
                                                + "?color=" + encodeURIComponent(iconTint)
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 100
                                    spacing: 1

                                    RowLayout {
                                        spacing: 6
                                        Layout.fillWidth: true

                                        Text {
                                            text: modelData.name || modelData.address
                                            textFormat: Text.PlainText
                                            color: root.pal.textPrimary
                                            font.pixelSize: Theme.sp(13)
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                        }

                                        Rectangle {
                                            visible: modelData.battery !== undefined && modelData.battery >= 0
                                            height: 18
                                            width: batLbl.implicitWidth + 10
                                            radius: 9
                                            color: root.acc.selected_tint

                                            Text {
                                                id: batLbl
                                                anchors.centerIn: parent
                                                text: modelData.battery + "%"
                                                color: root.acc.primary
                                                font.pixelSize: Theme.sp(10)
                                                font.weight: Font.DemiBold
                                            }
                                        }
                                    }

                                    Text {
                                        text: (isConnected ? "Connected" : "Not connected") + " · " + modelData.address
                                        color: isConnected ? root.pal.success : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }

                                TinexusButton {
                                    text: isConnecting ? "Connecting..." : (isConnected ? "Disconnect" : "Connect")
                                    primary: !isConnected && !isConnecting
                                    enabled: !isConnecting && root.curConnectingAddr.length === 0
                                    onClicked: {
                                        if (typeof bridge === "undefined") return
                                        if (isConnected) bridge.disconnectBluetoothDevice(modelData.address)
                                        else bridge.pairBluetoothDevice(modelData.address)
                                    }
                                }

                                TinexusButton {
                                    text: "Forget"
                                    iconName: "window-close-symbolic"
                                    destructive: true
                                    enabled: !isConnecting
                                    onClicked: if (typeof bridge !== "undefined") bridge.removeBluetoothDevice(modelData.address)
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.leftMargin: 58
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.pal.borderSubtle
                                visible: index < root.myDevices.length - 1
                            }
                        }
                    }
                }
            }
        }

        // ── Section 2: Nearby Devices (Discovered Unpaired) ────────────────
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: root.curAvail && root.curEnabled

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                Layout.rightMargin: 2
                Layout.topMargin: 2

                Text {
                    text: "Nearby Devices"
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                }

                Item { Layout.fillWidth: true }

                TinexusButton {
                    text: root.curScanning ? "Stop Scan" : "Scan"
                    iconName: root.curScanning ? "window-close-symbolic" : "view-refresh-symbolic"
                    onClicked: {
                        if (typeof bridge === "undefined") return
                        if (root.curScanning) bridge.stopBluetoothDiscovery()
                        else bridge.startBluetoothDiscovery()
                    }
                }
            }

            TinexusCard {
                Layout.fillWidth: true
                implicitHeight: nearbyCol.implicitHeight

                ColumnLayout {
                    id: nearbyCol
                    anchors.fill: parent
                    spacing: 0

                    Text {
                        visible: root.nearbyDevices.length === 0
                        text: root.curScanning
                              ? "Scanning for nearby Bluetooth devices..."
                              : "No nearby devices found. Put your device in pairing mode and click Scan."
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                        Layout.margins: 16
                    }

                    Repeater {
                        model: root.nearbyDevices

                        delegate: Item {
                            required property var modelData
                            required property int index
                            readonly property bool isPairing: root.curConnectingAddr === modelData.address

                            Layout.fillWidth: true
                            height: Math.round(48 * Math.max(1.0, Theme.fontScale * 0.94))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 12
                                spacing: 12

                                Image {
                                    width: 17
                                    height: 17
                                    sourceSize: Qt.size(17, 17)
                                    fillMode: Image.PreserveAspectFit
                                    source: "image://tinexus/"
                                            + (modelData.iconName || "bluetooth-symbolic")
                                            + "?color=" + encodeURIComponent(root.pal.textSecondary)
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 100
                                    spacing: 1

                                    Text {
                                        text: modelData.name || modelData.address
                                        textFormat: Text.PlainText
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: modelData.address
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }
                                }

                                TinexusButton {
                                    text: isPairing ? "Pairing..." : "Pair"
                                    primary: true
                                    enabled: !isPairing && root.curConnectingAddr.length === 0
                                    onClicked: if (typeof bridge !== "undefined") bridge.pairBluetoothDevice(modelData.address)
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.leftMargin: 45
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.pal.borderSubtle
                                visible: index < root.nearbyDevices.length - 1
                            }
                        }
                    }
                }
            }
        }

        Item { height: 14 }
    }

    // ── Interactive BlueZ Agent Pairing Confirmation / PIN Modal ───────────
    BaseModal {
        id: pairPromptPopup
        open: root.curPromptOpen
        closeOnBackdropClick: false
        closeOnEscape: true
        cardWidth: Math.min(400, Math.max(300, width - 40))
        cardHeight: pairPromptCol.implicitHeight + 36
        initialFocusItem: (root.curPromptMode === "pin" || root.curPromptMode === "passkey") ? pinInput : null
        onOpened: pinInput.text = ""
        onCloseRequested: if (typeof bridge !== "undefined") bridge.respondBluetoothPairing(false, "")

        ColumnLayout {
            id: pairPromptCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Image {
                    width: 18
                    height: 18
                    sourceSize: Qt.size(18, 18)
                    fillMode: Image.PreserveAspectFit
                    source: "image://tinexus/bluetooth-symbolic?color=" + encodeURIComponent(root.acc.primary)
                }

                Text {
                    text: "Bluetooth Pairing Request"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(14)
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
            }

            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(12)
                text: {
                    if (root.curPromptMode === "confirm") {
                        return "Confirm that this passkey is also shown on \"" + root.curPromptDevice + "\":"
                    }
                    if (root.curPromptMode === "display") {
                        return "Type this code on \"" + root.curPromptDevice + "\" and press Enter:"
                    }
                    if (root.curPromptMode === "pin" || root.curPromptMode === "passkey") {
                        return "Enter the pairing PIN or passkey for \"" + root.curPromptDevice + "\":"
                    }
                    return "Allow \"" + root.curPromptDevice + "\" to pair and connect?"
                }
            }

            Rectangle {
                visible: root.curPromptMode === "confirm" || root.curPromptMode === "display"
                Layout.fillWidth: true
                height: 48
                radius: 8
                color: root.pal.bgSidebar
                border.color: root.pal.borderHairline
                border.width: 1

                Text {
                    anchors.centerIn: parent
                    text: root.curPromptCode
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(22)
                    font.weight: Font.Bold
                    font.family: "monospace"
                    font.letterSpacing: 4
                }
            }

            Rectangle {
                visible: root.curPromptMode === "pin" || root.curPromptMode === "passkey"
                Layout.fillWidth: true
                height: 34
                radius: 7
                color: root.pal.inputBg
                border.color: pinInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                border.width: pinInput.activeFocus ? 2 : 1

                TextInput {
                    id: pinInput
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(13)
                    font.family: "monospace"
                    inputMethodHints: root.curPromptMode === "passkey" ? Qt.ImhDigitsOnly : Qt.ImhNone
                    validator: root.curPromptMode === "passkey" ? passkeyValidator : null
                    clip: true
                    onAccepted: {
                        if (typeof bridge === "undefined") return
                        const needsPin = (root.curPromptMode === "pin" || root.curPromptMode === "passkey")
                        if (needsPin && (text.trim().length === 0 || !acceptableInput)) return
                        bridge.respondBluetoothPairing(true, text.trim())
                    }
                }
            }

            RegularExpressionValidator {
                id: passkeyValidator
                regularExpression: /^[0-9]{1,6}$/
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                TinexusButton {
                    text: root.curPromptMode === "display" ? "Close" : "Cancel"
                    onClicked: if (typeof bridge !== "undefined") bridge.respondBluetoothPairing(false, "")
                }

                TinexusButton {
                    visible: root.curPromptMode !== "display"
                    text: "Pair"
                    primary: true
                    enabled: {
                        if (root.curPromptMode === "pin") return pinInput.text.trim().length > 0
                        if (root.curPromptMode === "passkey") return pinInput.text.trim().length > 0 && pinInput.acceptableInput
                        return true
                    }
                    onClicked: if (typeof bridge !== "undefined") bridge.respondBluetoothPairing(true, pinInput.text.trim())
                }
            }
        }
    }
}
