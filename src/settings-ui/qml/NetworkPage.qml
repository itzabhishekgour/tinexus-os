import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    signal requestWifiPassword(string ssid)

    ColumnLayout {
        width: Math.min(parent.width - 48, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 4 }

        // ── 1. Master Wi-Fi Banner Card ───────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: 74

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 14

                // Large Wi-Fi Squircle Icon
                TinexusSquircleIcon {
                    iconSize: 36
                    glyphSize: 18
                    iconColor: root.acc.primary
                    iconId: "wifi"
                }

                ColumnLayout {
                    spacing: 1
                    Layout.fillWidth: true

                    Text {
                        text: "Wi-Fi"
                        color: root.pal.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }

                    Text {
                        text: "Set up Wi-Fi to wirelessly connect your computer to the internet. Turn on Wi-Fi, then choose a network to join."
                        color: root.pal.textSecondary
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }

                TinexusSwitch {
                    checked: bridge.wifiEnabled
                    onToggled: (val) => bridge.setWifiEnabled(val)
                }
            }
        }

        // ── 2. Connected Network ──────────────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: bridge.wifiEnabled && bridge.connectedSsid.length > 0

            Text {
                text: "CURRENT CONNECTION"
                color: root.pal.textSecondary
                font.pixelSize: 11
                font.weight: Font.Medium
                Layout.leftMargin: 6
            }

            TinexusCard {
                Layout.fillWidth: true
                implicitHeight: 52

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 12

                    // Green status dot
                    Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: root.pal.success
                    }

                    ColumnLayout {
                        spacing: 1
                        Layout.fillWidth: true

                        Text {
                            text: bridge.connectedSsid
                            color: root.pal.textPrimary
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }

                        Text {
                            text: "Connected  •  " + (bridge.ipAddress.length > 0 ? bridge.ipAddress : "Active")
                            color: root.pal.textSecondary
                            font.pixelSize: 11
                        }
                    }

                    // Lock icon (vector)
                    Item {
                        width: 12; height: 14
                        Rectangle {
                            x: 2; y: 6; width: 8; height: 8; radius: 1.5
                            color: root.pal.textSecondary
                        }
                        Rectangle {
                            x: 4; y: 1; width: 4; height: 6; radius: 2
                            color: "transparent"
                            border.color: root.pal.textSecondary; border.width: 1.5
                        }
                    }

                    // Wi-Fi signal bars (vector)
                    Canvas {
                        width: 18; height: 14
                        property int bars: bridge.connectedSignalBars > 0 ? bridge.connectedSignalBars : 4
                        property string activeCol: root.pal.textPrimary
                        property string inactiveCol: root.pal.borderHairline
                        onActiveColChanged: requestPaint()
                        onInactiveColChanged: requestPaint()
                        onBarsChanged: requestPaint()
                        Component.onCompleted: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var cx = width / 2, cy = height - 2
                            var radii = [4, 6.5, 9, 11.5]
                            for (var i = 0; i < 4; i++) {
                                ctx.beginPath()
                                ctx.strokeStyle = i < bars ? activeCol : inactiveCol
                                ctx.lineWidth = 1.5
                                ctx.arc(cx, cy, radii[i], Math.PI * 1.25, Math.PI * 1.75, false)
                                ctx.stroke()
                            }
                            ctx.beginPath()
                            ctx.fillStyle = activeCol
                            ctx.arc(cx, cy, 1.5, 0, 2 * Math.PI)
                            ctx.fill()
                        }
                    }

                    TinexusButton {
                        text: "Details..."
                        onClicked: detailsPopup.open()
                    }

                    TinexusButton {
                        text: "Disconnect"
                        onClicked: bridge.disconnectWifi()
                    }
                }
            }
        }

        // ── 3. Known Networks Section ─────────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: bridge.wifiEnabled && bridge.connectedSsid.length > 0

            Text {
                text: "KNOWN NETWORKS"
                color: root.pal.textSecondary
                font.pixelSize: 11
                font.weight: Font.Medium
                Layout.leftMargin: 6
            }

            TinexusCard {
                Layout.fillWidth: true
                implicitHeight: 44

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 10

                    Text {
                        text: "✓"
                        color: root.acc.primary
                        font.pixelSize: 13
                        font.bold: true
                    }

                    Text {
                        text: bridge.connectedSsid
                        color: root.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.Normal
                        Layout.fillWidth: true
                    }

                    // Lock icon (vector)
                    Item {
                        width: 12; height: 14
                        Rectangle {
                            x: 2; y: 6; width: 8; height: 8; radius: 1.5
                            color: root.pal.textSecondary
                        }
                        Rectangle {
                            x: 4; y: 1; width: 4; height: 6; radius: 2
                            color: "transparent"
                            border.color: root.pal.textSecondary; border.width: 1.5
                        }
                    }

                    // Wi-Fi signal bars (vector)
                    Canvas {
                        width: 18; height: 14
                        property int bars: bridge.connectedSignalBars > 0 ? bridge.connectedSignalBars : 4
                        property string activeCol: root.pal.textPrimary
                        property string inactiveCol: root.pal.borderHairline
                        onActiveColChanged: requestPaint()
                        onInactiveColChanged: requestPaint()
                        onBarsChanged: requestPaint()
                        Component.onCompleted: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var cx = width / 2, cy = height - 2
                            var radii = [4, 6.5, 9, 11.5]
                            for (var i = 0; i < 4; i++) {
                                ctx.beginPath()
                                ctx.strokeStyle = i < bars ? activeCol : inactiveCol
                                ctx.lineWidth = 1.5
                                ctx.arc(cx, cy, radii[i], Math.PI * 1.25, Math.PI * 1.75, false)
                                ctx.stroke()
                            }
                            ctx.beginPath()
                            ctx.fillStyle = activeCol
                            ctx.arc(cx, cy, 1.5, 0, 2 * Math.PI)
                            ctx.fill()
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 22
                        radius: 11
                        color: optArea.containsMouse ? root.pal.hoverFill : "transparent"
                        border.color: root.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "···"
                            color: root.pal.textSecondary
                            font.pixelSize: 12
                            font.bold: true
                        }

                        MouseArea {
                            id: optArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: detailsPopup.open()
                        }
                    }
                }
            }
        }

        // ── 4. Other Networks Section ─────────────────────────────────────
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: bridge.wifiEnabled

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 6
                Layout.rightMargin: 6

                Text {
                    text: "OTHER NETWORKS"
                    color: root.pal.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: bridge.isScanning ? "Scanning..." : "Scan"
                    color: root.acc.primary
                    font.pixelSize: 11
                    font.weight: Font.Medium

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: bridge.triggerWifiScan()
                    }
                }
            }

            TinexusCard {
                Layout.fillWidth: true
                implicitHeight: networkListCol.implicitHeight + 8

                ColumnLayout {
                    id: networkListCol
                    anchors.fill: parent
                    anchors.margins: 4
                    spacing: 0

                    Repeater {
                        model: bridge.wifiNetworks

                        delegate: ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0

                            Rectangle {
                                Layout.fillWidth: true
                                height: 40
                                radius: 6
                                color: rowHoverArea.containsMouse ? root.pal.hoverFill : "transparent"

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Text {
                                        text: modelData.ssid.length > 0 ? modelData.ssid : "<Hidden Network>"
                                        color: root.pal.textPrimary
                                        font.pixelSize: 13
                                        font.weight: Font.Normal
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                    }

                                    TinexusButton {
                                        text: modelData.connected ? "Connected" : "Connect"
                                        primary: false
                                        visible: rowHoverArea.containsMouse || modelData.connected
                                        enabled: !modelData.connected
                                        onClicked: {
                                            if (modelData.secured) {
                                                root.requestWifiPassword(modelData.ssid)
                                            } else {
                                                bridge.connectWifi(modelData.ssid, "")
                                            }
                                        }
                                    }

                                    // Lock icon (vector) — shown for secured networks
                                    Item {
                                        width: 11; height: 13
                                        visible: modelData.secured
                                        Rectangle {
                                            x: 2; y: 5; width: 7; height: 7; radius: 1.5
                                            color: root.pal.textSecondary
                                        }
                                        Rectangle {
                                            x: 3.5; y: 0.5; width: 4; height: 5.5; radius: 2
                                            color: "transparent"
                                            border.color: root.pal.textSecondary; border.width: 1.5
                                        }
                                    }

                                    Row {
                                        spacing: 2
                                        Repeater {
                                            model: 4
                                            Rectangle {
                                                width: 3
                                                height: 4 + index * 3
                                                radius: 1
                                                color: index < modelData.bars ? root.pal.textPrimary : root.pal.borderHairline
                                                anchors.bottom: parent.bottom
                                            }
                                        }
                                    }

                                    Rectangle {
                                        width: 20
                                        height: 20
                                        radius: 10
                                        color: "transparent"
                                        border.color: root.pal.borderHairline
                                        border.width: 1

                                        Text {
                                            anchors.centerIn: parent
                                            text: "···"
                                            color: root.pal.textSecondary
                                            font.pixelSize: 11
                                            font.bold: true
                                        }
                                    }
                                }

                                MouseArea {
                                    id: rowHoverArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        if (modelData.secured) {
                                            root.requestWifiPassword(modelData.ssid)
                                        } else {
                                            bridge.connectWifi(modelData.ssid, "")
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.leftMargin: 12
                                Layout.rightMargin: 12
                                height: 1
                                color: root.pal.borderSubtle
                                visible: index < bridge.wifiNetworks.length - 1
                            }
                        }
                    }

                    // Empty scan state
                    Text {
                        text: "No wireless networks detected nearby."
                        color: root.pal.textSecondary
                        font.pixelSize: 12
                        visible: bridge.wifiNetworks.length === 0
                        Layout.alignment: Qt.AlignHCenter
                        Layout.margins: 14
                    }

                    // Bottom "Other..." row
                    Item {
                        Layout.fillWidth: true
                        height: 36

                        RowLayout {
                            anchors.fill: parent
                            anchors.rightMargin: 10

                            Item { Layout.fillWidth: true }

                            TinexusButton {
                                text: "Other..."
                                onClicked: root.requestWifiPassword("")
                            }
                        }
                    }
                }
            }
        }

        // ── 5. Ask to Join Networks ───────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: askCol.implicitHeight + 20

            ColumnLayout {
                id: askCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: "Ask to join networks"
                        color: root.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.Normal
                    }

                    Item { Layout.fillWidth: true }

                    TinexusComboBox {
                        model: ["Notify", "Ask", "Off"]
                        currentIndex: typeof bridge !== "undefined" ? bridge.askToJoinMode : 0
                        onActivated: (index) => bridge.setAskToJoinMode(index)
                    }
                }

                Text {
                    text: "Known networks will be joined automatically. If no known networks are available, you will be notified of available networks."
                    color: root.pal.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
            }
        }

        // Section Title: Wired Ethernet
        Text {
            text: "ETHERNET (WIRED)"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: ethCol.implicitHeight + 16

            ColumnLayout {
                id: ethCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                Text {
                    visible: !bridge.ethernetDevices || bridge.ethernetDevices.length === 0
                    text: "No wired Ethernet adapters detected."
                    color: root.pal.textSecondary
                    font.pixelSize: 12
                    Layout.margins: 4
                }

                Repeater {
                    model: bridge.ethernetDevices
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        height: 46
                        radius: 6
                        color: root.pal.bgSidebar
                        border.color: modelData.connected ? root.pal.success : root.pal.borderSubtle
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            Rectangle {
                                width: 8
                                height: 8
                                radius: 4
                                color: modelData.connected ? root.pal.success : (modelData.carrier ? root.pal.warning : root.pal.textDisabled)
                            }

                            ColumnLayout {
                                spacing: 1
                                Layout.fillWidth: true

                                Text {
                                    text: modelData.device +
                                          (modelData.isUsb ? " (USB Tethering)" : "") +
                                          (modelData.connection && modelData.connection.length > 0 ? ("  •  " + modelData.connection) : "")
                                    color: root.pal.textPrimary
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: {
                                        if (modelData.connected) {
                                            return "Connected" + (modelData.ip4 && modelData.ip4.length > 0 ? ("  •  " + modelData.ip4) : "")
                                        }
                                        if (modelData.carrier || modelData.isUsb) {
                                            return (modelData.isUsb ? "USB tether ready" : "Cable plugged in") + " • Disconnected"
                                        }
                                        return modelData.managed === false ? "Unmanaged interface • Click Connect" : "Cable unplugged"
                                    }
                                    color: root.pal.textSecondary
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            TinexusButton {
                                text: modelData.connected ? "Disconnect" : "Connect"
                                primary: !modelData.connected
                                enabled: modelData.connected || modelData.carrier || modelData.isUsb || modelData.managed === false
                                onClicked: {
                                    if (modelData.connected) bridge.disconnectEthernet(modelData.device)
                                    else bridge.connectEthernet(modelData.device)
                                }
                            }
                        }
                    }
                }
            }
        }

        // Section Title: Physical Adapters
        Text {
            text: "PHYSICAL NETWORK ADAPTERS"
            color: root.pal.textSecondary
            font.pixelSize: 11
            font.weight: Font.Medium
            Layout.leftMargin: 6
        }

        // ── 6. Physical Network Adapters ──────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: adapterCol.implicitHeight + 16

            ColumnLayout {
                id: adapterCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: "Hardware Interfaces"
                        color: root.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.Normal
                    }

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        text: "Refresh"
                        onClicked: bridge.refreshNetworkInterfaces()
                    }
                }

                Repeater {
                    model: bridge.networkInterfaces
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        height: 36
                        radius: 6
                        color: root.pal.bgSidebar
                        border.color: root.pal.borderSubtle
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 10

                            Text {
                                text: modelData.name + (modelData.isWireless ? " (Wi-Fi)" : " (Ethernet)")
                                color: root.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }

                            Rectangle {
                                width: 6
                                height: 6
                                radius: 3
                                color: modelData.state === "up" ? root.pal.success : root.pal.error
                            }

                            Text {
                                text: modelData.state.toUpperCase()
                                color: modelData.state === "up" ? root.pal.success : root.pal.error
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Item { Layout.fillWidth: true }

                            Text {
                                text: (modelData.ip4.length > 0 ? ("IPv4: " + modelData.ip4) : "No IPv4") +
                                      (modelData.mac && modelData.mac.length > 0 ? ("  •  " + modelData.mac) : "")
                                color: root.pal.textSecondary
                                font.pixelSize: 11
                                font.family: "monospace"
                            }
                        }
                    }
                }
            }
        }

        Item { height: 10 }
    }

    // ── Details Dialog Popup ───────────────────────────────────────────────
    Popup {
        id: detailsPopup
        anchors.centerIn: parent
        width: 360
        height: 240
        modal: true
        focus: true

        background: Rectangle {
            color: root.pal.bgCard
            radius: 12
            border.color: root.pal.borderHairline
            border.width: 1
        }

        contentItem: ColumnLayout {
            anchors.margins: 16
            spacing: 12

            Text {
                text: "Network Details"
                color: root.pal.textPrimary
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            RowLayout {
                Layout.fillWidth: true
                Text { text: "Network Name (SSID):"; color: root.pal.textSecondary; font.pixelSize: 12 }
                Item { Layout.fillWidth: true }
                Text { text: bridge.connectedSsid; color: root.pal.textPrimary; font.pixelSize: 12; font.weight: Font.Medium }
            }

            RowLayout {
                Layout.fillWidth: true
                Text { text: "IPv4 Address:"; color: root.pal.textSecondary; font.pixelSize: 12 }
                Item { Layout.fillWidth: true }
                Text {
                    text: bridge.ipAddress.length > 0 ? bridge.ipAddress : (bridge.connectedSsid.length > 0 ? "Acquiring IPv4..." : "Not Connected")
                    color: root.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "monospace"
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Text { text: "Hardware Interface:"; color: root.pal.textSecondary; font.pixelSize: 12 }
                Item { Layout.fillWidth: true }
                Text {
                    text: (bridge.activeInterface && bridge.activeInterface.length > 0) ? bridge.activeInterface : "Disconnected"
                    color: root.pal.textPrimary
                    font.pixelSize: 12
                    font.family: "monospace"
                }
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                TinexusButton {
                    text: "Done"
                    primary: true
                    onClicked: detailsPopup.close()
                }
            }
        }
    }
}
