// ============================================================================
// WifiQuickFlyout.qml — Inline Topbar Wi-Fi Quick Controls with LiquidGlass
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 308
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property int listAreaHeight: {
        if (!bridge || !bridge.wifiEnabled) return 76
        var count = bridge.wifiNetworks ? bridge.wifiNetworks.length : 0
        if (count === 0) return 76
        var rowsH = Math.min(220, count * 44)
        return passwordTargetSsid.length > 0 ? Math.min(276, rowsH + 62) : rowsH
    }
    readonly property bool ethConnected: typeof bridge !== "undefined" && bridge.ethernetConnected
    readonly property int wiredBannerHeight: ethConnected ? 36 : 0
    readonly property int cardHeight: 112 + wiredBannerHeight + listAreaHeight + ((typeof bridge !== "undefined" && bridge.wifiErrorMessage && bridge.wifiErrorMessage.length > 0) ? 34 : 0)

    property string passwordTargetSsid: ""
    property string passwordText: ""
    property bool showPassword: false
    property string statusHint: ""

    onPasswordTargetSsidChanged: {
        if (typeof bridge !== "undefined" && typeof bridge.setWifiInputActive === "function") {
            bridge.setWifiInputActive(passwordTargetSsid.length > 0)
        }
    }

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onWifiFlyoutOpenChanged() {
            if (!bridge.wifiFlyoutOpen) {
                root.passwordTargetSsid = ""
                root.passwordText = ""
                root.showPassword = false
            }
        }
    }

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        LiquidGlass {
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 14
            blurAmount: 28
            fluidOpacity: root.isDark ? 0.82 : 0.84
            shadowEnabled: true
            topSpecularOpacity: root.isDark ? 0.14 : 0.45
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 8

            // ── Header: Title + Scan + Power Switch ───────────────────
            RowLayout {
                Layout.fillWidth: true
                height: 26
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: "Wi-Fi"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.bold: true
                    }

                    Text {
                        text: typeof bridge !== "undefined"
                              ? (bridge.wifiScanning ? "Scanning networks..." : bridge.wifiStatusMessage)
                              : "Not connected"
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 10
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                // Refresh / Rescan button
                Rectangle {
                    width: 24
                    height: 24
                    radius: 6
                    visible: typeof bridge !== "undefined" && bridge.wifiEnabled
                    color: rescanMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    Image {
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        fillMode: Image.PreserveAspectFit
                        opacity: (typeof bridge !== "undefined" && bridge.wifiScanning) ? 0.5 : 0.9
                        source: "image://icon/view-refresh-symbolic?color=" + root.pal.textPrimary
                    }

                    MouseArea {
                        id: rescanMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.scanWifiNetworks()
                        }
                    }
                }

                // Tactile Spring Toggle Switch
                Rectangle {
                    id: wifiSwitch
                    readonly property bool checked: typeof bridge !== "undefined" ? bridge.wifiEnabled : false
                    width: 38
                    height: 22
                    radius: 11
                    color: checked ? root.acc.primary : root.pal.borderHairline
                    border.color: root.pal.borderSubtle
                    border.width: 1
                    Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 9
                        y: 2
                        x: wifiSwitch.checked ? (parent.width - width - 2) : 2
                        color: wifiSwitch.checked ? root.acc.btn_text : "#FFFFFF"
                        border.color: Qt.rgba(0, 0, 0, root.isDark ? 0.22 : 0.16)
                        border.width: 1
                        Behavior on x {
                            SpringAnimation { spring: 6.0; damping: 0.72; epsilon: 0.25 }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                root.passwordTargetSsid = ""
                                root.passwordText = ""
                                root.showPassword = false
                                bridge.setWifiEnabled(!bridge.wifiEnabled)
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // ── Wired / USB Tethering Active Banner ───────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 30
                radius: 8
                visible: root.ethConnected
                color: root.isDark ? Qt.rgba(74 / 255.0, 222 / 255.0, 128 / 255.0, 0.14) : Qt.rgba(21 / 255.0, 128 / 255.0, 61 / 255.0, 0.10)
                border.width: 1
                border.color: root.pal.success

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/network-wired-symbolic?color=" + root.pal.success
                    }

                    Text {
                        text: typeof bridge !== "undefined" && bridge.ethernetSummary.length > 0
                              ? bridge.ethernetSummary
                              : "Wired / USB Tethering Connected"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            // ── Inline Connection Error Banner ────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 28
                radius: 7
                visible: typeof bridge !== "undefined" && bridge.wifiErrorMessage && bridge.wifiErrorMessage.length > 0
                color: root.isDark ? Qt.rgba(248 / 255.0, 113 / 255.0, 113 / 255.0, 0.16) : Qt.rgba(220 / 255.0, 38 / 255.0, 38 / 255.0, 0.10)
                border.width: 1
                border.color: root.pal.error

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: Text.AlignVCenter
                    text: typeof bridge !== "undefined" ? bridge.wifiErrorMessage : ""
                    color: root.pal.error
                    font.family: "Inter"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }

            // ── Wi-Fi Off / Empty State ───────────────────────────────
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.listAreaHeight
                visible: typeof bridge === "undefined" || !bridge.wifiEnabled || !bridge.wifiNetworks || bridge.wifiNetworks.length === 0

                Column {
                    anchors.centerIn: parent
                    spacing: 4

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: (typeof bridge !== "undefined" && !bridge.wifiEnabled)
                              ? "Wi-Fi is turned off"
                              : ((typeof bridge !== "undefined" && bridge.wifiScanning) ? "Searching for Wi-Fi networks..." : "No networks in range")
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                }
            }

            // ── Nearby Networks List ──────────────────────────────────
            ListView {
                id: apListView
                Layout.fillWidth: true
                Layout.preferredHeight: root.listAreaHeight
                clip: true
                spacing: 4
                visible: typeof bridge !== "undefined" && bridge.wifiEnabled && bridge.wifiNetworks && bridge.wifiNetworks.length > 0
                model: typeof bridge !== "undefined" ? bridge.wifiNetworks : []

                delegate: Column {
                    width: apListView.width
                    spacing: 4

                    readonly property bool isConnected: modelData.connected === true
                    readonly property bool isPrompting: root.passwordTargetSsid === modelData.ssid
                    readonly property string sigIcon: {
                        var b = modelData.bars || 1
                        if (b >= 4) return "network-wireless-signal-excellent-symbolic"
                        if (b === 3) return "network-wireless-signal-good-symbolic"
                        if (b === 2) return "network-wireless-signal-ok-symbolic"
                        return "network-wireless-signal-weak-symbolic"
                    }

                    Rectangle {
                        width: parent.width
                        height: 40
                        radius: 9
                        color: isConnected
                               ? root.acc.selected_tint
                               : (apMouse.containsMouse ? root.pal.hoverFill : root.pal.bgCard)
                        border.color: isConnected ? root.acc.primary : root.pal.borderSubtle
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 9

                            Image {
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                sourceSize.width: 16
                                sourceSize.height: 16
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/" + sigIcon + "?color=" + (isConnected ? root.acc.primary : root.pal.textPrimary)
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                Text {
                                    text: modelData.ssid || ""
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: isConnected ? Font.DemiBold : Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: isConnected
                                          ? ((bridge.wifiIpAddress && bridge.wifiIpAddress.length > 0) ? bridge.wifiIpAddress : "Connected")
                                          : (modelData.security || "Open")
                                    color: isConnected ? root.acc.primary : root.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            // Lock icon for secured networks when not connected
                            Image {
                                Layout.preferredWidth: 12
                                Layout.preferredHeight: 12
                                sourceSize.width: 12
                                sourceSize.height: 12
                                visible: !isConnected && modelData.secured === true
                                opacity: 0.72
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/changes-prevent-symbolic?color=" + root.pal.textSecondary
                            }

                            // Connected Checkmark + Disconnect pill
                            Rectangle {
                                visible: isConnected
                                Layout.preferredWidth: disTxt.implicitWidth + 14
                                Layout.preferredHeight: 22
                                radius: 6
                                color: disMouse.containsMouse
                                       ? (root.isDark ? Qt.rgba(248/255.0, 113/255.0, 113/255.0, 0.22) : Qt.rgba(220/255.0, 38/255.0, 38/255.0, 0.14))
                                       : root.pal.hoverFill

                                Text {
                                    id: disTxt
                                    anchors.centerIn: parent
                                    text: disMouse.containsMouse ? "Disconnect" : "✓"
                                    color: disMouse.containsMouse ? root.pal.error : root.acc.primary
                                    font.family: "Inter"
                                    font.pixelSize: disMouse.containsMouse ? 10 : 12
                                    font.bold: true
                                }

                                MouseArea {
                                    id: disMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined") bridge.disconnectWifi()
                                    }
                                }
                            }
                        }

                        MouseArea {
                            id: apMouse
                            anchors.fill: parent
                            anchors.rightMargin: isConnected ? 80 : 0
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge === "undefined") return
                                if (isConnected) return
                                if (modelData.secured === true) {
                                    if (root.passwordTargetSsid === modelData.ssid) {
                                        root.passwordTargetSsid = ""
                                        root.passwordText = ""
                                        passwordInput.text = ""
                                        root.showPassword = false
                                    } else {
                                        root.passwordText = ""
                                        passwordInput.text = ""
                                        root.showPassword = false
                                        root.passwordTargetSsid = modelData.ssid
                                        Qt.callLater(function() { passwordInput.forceActiveFocus() })
                                    }
                                } else {
                                    root.passwordTargetSsid = ""
                                    root.passwordText = ""
                                    passwordInput.text = ""
                                    bridge.connectWifi(modelData.ssid, "")
                                }
                            }
                        }
                    }

                    // Inline Password Entry Box for Secured AP
                    Rectangle {
                        width: parent.width
                        height: 46
                        radius: 9
                        visible: isPrompting
                        color: root.pal.bgCard
                        border.color: passwordInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 6
                            spacing: 6

                            TextInput {
                                id: passwordInput
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                verticalAlignment: TextInput.AlignVCenter
                                echoMode: root.showPassword ? TextInput.Normal : TextInput.Password
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                clip: true
                                selectByMouse: true
                                focus: isPrompting
                                onTextChanged: root.passwordText = text
                                Keys.onReturnPressed: {
                                    if (text.length > 0 && typeof bridge !== "undefined") {
                                        var pw = text
                                        var targetSsid = modelData.ssid
                                        text = ""
                                        root.passwordText = ""
                                        root.passwordTargetSsid = ""
                                        root.showPassword = false
                                        bridge.connectWifi(targetSsid, pw)
                                    }
                                }
                                Keys.onEscapePressed: {
                                    text = ""
                                    root.passwordTargetSsid = ""
                                    root.passwordText = ""
                                    root.showPassword = false
                                }

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: "Enter Wi-Fi password..."
                                    color: root.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    visible: !passwordInput.text
                                }
                            }

                            // Show / Hide Password Eye Toggle
                            Rectangle {
                                Layout.preferredWidth: 26
                                Layout.preferredHeight: 26
                                radius: 6
                                color: eyeMouse.containsMouse ? root.pal.hoverFill : "transparent"

                                Image {
                                    anchors.centerIn: parent
                                    width: 14
                                    height: 14
                                    sourceSize.width: 28
                                    sourceSize.height: 28
                                    fillMode: Image.PreserveAspectFit
                                    opacity: root.showPassword ? 0.95 : 0.65
                                    source: "image://icon/" + (root.showPassword ? "view-conceal-symbolic" : "view-reveal-symbolic") + "?color=" + root.pal.textPrimary
                                }

                                MouseArea {
                                    id: eyeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.showPassword = !root.showPassword
                                        passwordInput.forceActiveFocus()
                                    }
                                }
                            }

                            Rectangle {
                                Layout.preferredWidth: 64
                                Layout.preferredHeight: 28
                                radius: 6
                                color: (root.passwordText.length > 0) ? root.acc.primary : root.pal.hoverFill
                                opacity: (root.passwordText.length > 0) ? 1.0 : 0.65

                                Text {
                                    anchors.centerIn: parent
                                    text: "Join"
                                    color: (root.passwordText.length > 0) ? root.acc.btn_text : root.pal.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: root.passwordText.length > 0
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined") {
                                            var pw = passwordInput.text
                                            var targetSsid = modelData.ssid
                                            passwordInput.text = ""
                                            root.passwordTargetSsid = ""
                                            root.passwordText = ""
                                            root.showPassword = false
                                            bridge.connectWifi(targetSsid, pw)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // ── Inline Connection Error Banner ────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 28
                radius: 7
                visible: typeof bridge !== "undefined" && bridge.wifiErrorMessage && bridge.wifiErrorMessage.length > 0
                color: root.isDark ? Qt.rgba(248 / 255.0, 113 / 255.0, 113 / 255.0, 0.16) : Qt.rgba(220 / 255.0, 38 / 255.0, 38 / 255.0, 0.10)
                border.width: 1
                border.color: root.pal.error

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: Text.AlignVCenter
                    text: typeof bridge !== "undefined" ? bridge.wifiErrorMessage : ""
                    color: root.pal.error
                    font.family: "Inter"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }

            // ── Footer: Network Settings... ───────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 30
                radius: 8
                color: netSetMouse.containsMouse ? root.pal.hoverFill : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        sourceSize.width: 14
                        sourceSize.height: 14
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/preferences-system-network-symbolic?color=" + root.acc.primary
                    }

                    Text {
                        text: "Network Settings..."
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        Layout.fillWidth: true
                    }

                    Text {
                        text: "›"
                        color: root.pal.textSecondary
                        font.pixelSize: 14
                    }
                }

                MouseArea {
                    id: netSetMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") bridge.openWifiSettings()
                    }
                }
            }
        }
    }
}
