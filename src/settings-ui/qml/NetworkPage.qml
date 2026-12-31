// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "networkPage"

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() { pageStack.popSubPage() }
    function resetSubPage() { pageStack.resetToRoot() }

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool curWifiEnabled: (typeof bridge !== "undefined") ? bridge.wifiEnabled : true
    readonly property bool curIsScanning: (typeof bridge !== "undefined") ? bridge.isScanning : false
    readonly property bool curIsConnecting: (typeof bridge !== "undefined") ? bridge.isConnecting : false
    readonly property string curConnectedSsid: (typeof bridge !== "undefined" && bridge.connectedSsid) ? bridge.connectedSsid : ""
    readonly property string curConnectingSsid: (typeof bridge !== "undefined" && bridge.connectingSsid) ? bridge.connectingSsid : ""
    readonly property string curIpAddr: (typeof bridge !== "undefined" && bridge.ipAddress) ? bridge.ipAddress : ""
    readonly property string curActiveIface: (typeof bridge !== "undefined" && bridge.activeInterface) ? bridge.activeInterface : ""
    readonly property string curStatusMsg: (typeof bridge !== "undefined" && bridge.statusMessage) ? bridge.statusMessage : ""
    readonly property int curConnectedBars: (typeof bridge !== "undefined") ? bridge.connectedSignalBars : 0
    readonly property string curWifiGw: (typeof bridge !== "undefined" && bridge.wifiGateway) ? bridge.wifiGateway : ""
    readonly property string curWifiDns: (typeof bridge !== "undefined" && bridge.wifiDns) ? bridge.wifiDns : ""
    readonly property string curWifiMac: (typeof bridge !== "undefined" && bridge.wifiMac) ? bridge.wifiMac : ""
    readonly property var curWifiDetails: (typeof bridge !== "undefined" && bridge.wifiDetails) ? bridge.wifiDetails : ({})
    readonly property var curWifiNets: (typeof bridge !== "undefined" && bridge.wifiNetworks) ? bridge.wifiNetworks : []
    readonly property var curSavedWifiNets: (typeof bridge !== "undefined" && bridge.savedWifiNetworks) ? bridge.savedWifiNetworks : []
    readonly property var curEthDevices: (typeof bridge !== "undefined" && bridge.ethernetDevices) ? bridge.ethernetDevices : []
    readonly property string curProxyMode: (typeof bridge !== "undefined" && bridge.proxyMode) ? bridge.proxyMode : "off"
    readonly property string curProxyHttpHost: (typeof bridge !== "undefined" && bridge.proxyHttpHost) ? bridge.proxyHttpHost : ""
    readonly property string curProxyHttpPort: (typeof bridge !== "undefined" && bridge.proxyHttpPort) ? bridge.proxyHttpPort : ""
    readonly property string curProxyHttpsHost: (typeof bridge !== "undefined" && bridge.proxyHttpsHost) ? bridge.proxyHttpsHost : ""
    readonly property string curProxyHttpsPort: (typeof bridge !== "undefined" && bridge.proxyHttpsPort) ? bridge.proxyHttpsPort : ""
    readonly property string curProxyBypass: (typeof bridge !== "undefined" && bridge.proxyBypass) ? bridge.proxyBypass : ""
    readonly property string curProxyTestHost: (typeof bridge !== "undefined" && bridge.proxyTestHost) ? bridge.proxyTestHost : "apt.tinexus.in"
    readonly property bool curProxyTesting: (typeof bridge !== "undefined") ? bridge.proxyTesting : false
    readonly property string curProxyTestResult: (typeof bridge !== "undefined" && bridge.proxyTestResult) ? bridge.proxyTestResult : ""
    readonly property bool curProxyTestOk: (typeof bridge !== "undefined") ? bridge.proxyTestOk : false
    readonly property bool curProxyApplying: (typeof bridge !== "undefined") ? bridge.proxyApplying : false
    readonly property string curProxyStatusMsg: (typeof bridge !== "undefined" && bridge.proxyStatusMessage) ? bridge.proxyStatusMessage : ""
    readonly property string curProxyValidationErr: (typeof bridge !== "undefined" && bridge.proxyValidationError) ? bridge.proxyValidationError : ""
    readonly property string proxySummaryText: {
        if (curProxyMode !== "manual") return qsTr("Off")
        if (curProxyHttpHost.length > 0 && curProxyHttpPort.length > 0) {
            return qsTr("Manual · %1:%2").arg(curProxyHttpHost).arg(curProxyHttpPort)
        }
        if (curProxyHttpsHost.length > 0 && curProxyHttpsPort.length > 0) {
            return qsTr("Manual · %1:%2").arg(curProxyHttpsHost).arg(curProxyHttpsPort)
        }
        return qsTr("Manual")
    }

    readonly property var primaryEth: {
        for (var i = 0; i < curEthDevices.length; i++) {
            if (curEthDevices[i].connected) return curEthDevices[i]
        }
        for (var j = 0; j < curEthDevices.length; j++) {
            if (curEthDevices[j].carrier || curEthDevices[j].isUsb) return curEthDevices[j]
        }
        return curEthDevices.length > 0 ? curEthDevices[0] : null
    }
    readonly property bool anyEthConnected: primaryEth !== null && Boolean(primaryEth.connected)
    readonly property bool anyEthReady: {
        for (var i = 0; i < curEthDevices.length; i++) {
            if (curEthDevices[i].carrier || curEthDevices[i].isUsb) return true
        }
        return false
    }

    // 0 = Wi-Fi (left slot), 1 = Ethernet (right slot)
    property int activeSlot: 0

    // Unified Properties / Details modal state
    property string detailsMode: "wifi" // "wifi" | "ethernet"
    property string detailsTitle: ""
    property string detailsSsid: ""
    property string detailsSecurity: ""
    property string detailsBssid: ""
    property bool detailsIsActiveConn: false
    property string detailsEthDevice: ""
    property bool detailsCanForget: false
    property var detailsRows: []

    signal requestWifiPassword(string ssid)

    Component.onCompleted: {
        if (anyEthConnected && curConnectedSsid.length === 0) {
            activeSlot = 1
        } else {
            activeSlot = 0
        }
    }

    function setNetworkSlot(slotIdx) {
        activeSlot = slotIdx === 1 ? 1 : 0
    }

    function closeDetailsPopup() {
        detailsPopup.open = false
    }

    function openProxySubPage() {
        if (typeof bridge !== "undefined") {
            bridge.clearProxyTestResult()
            bridge.reloadProxyConfig()
        }
        pageStack.pushSubPage(proxySubPage)
    }

    function wifiSignalIcon(bars) {
        if (!curWifiEnabled) return "network-wireless-offline-symbolic"
        if (bars >= 4) return "network-wireless-signal-excellent-symbolic"
        if (bars === 3) return "network-wireless-signal-good-symbolic"
        if (bars === 2) return "network-wireless-signal-ok-symbolic"
        if (bars === 1) return "network-wireless-signal-weak-symbolic"
        return "network-wireless-signal-none-symbolic"
    }

    function valOrDash(v) {
        if (v === undefined || v === null) return "—"
        var s = String(v).trim()
        return s.length > 0 ? s : "—"
    }

    function rebuildWifiDetailsRows() {
        var d = root.curWifiDetails || ({})
        if (root.detailsIsActiveConn) {
            var resolvedIp4 = (d.ip4 && String(d.ip4).length > 0) ? d.ip4 : root.curIpAddr
            var resolvedGw4 = (d.gateway && String(d.gateway).length > 0) ? d.gateway : root.curWifiGw
            var resolvedDns4 = (d.dns && String(d.dns).length > 0) ? d.dns : root.curWifiDns
            var resolvedMac = (d.mac && String(d.mac).length > 0) ? d.mac : root.curWifiMac
            var resolvedSec = (d.security && String(d.security).length > 0) ? d.security : root.detailsSecurity
            detailsRows = [
                { label: "SSID", value: valOrDash(root.detailsSsid || d.ssid), mono: false },
                { label: "Protocol", value: valOrDash(d.protocol), mono: false },
                { label: "Security type", value: valOrDash(resolvedSec), mono: false },
                { label: "Manufacturer", value: valOrDash(d.manufacturer), mono: false },
                { label: "Description", value: valOrDash(d.description), mono: false },
                { label: "Driver version", value: valOrDash(d.driverVersion), mono: true },
                { label: "Network band (channel)", value: valOrDash(d.bandChannel), mono: false },
                { label: "Aggregated link speed (Receive/Transmit)", value: valOrDash(d.linkSpeed), mono: true },
                { label: "IPv6 address", value: valOrDash(d.ipv6), mono: true },
                { label: "Link-local IPv6 address", value: valOrDash(d.ipv6LinkLocal), mono: true },
                { label: "IPv6 default gateway", value: valOrDash(d.ipv6Gateway), mono: true },
                { label: "IPv6 DNS servers", value: valOrDash(d.ipv6Dns), mono: true },
                { label: "IPv4 address", value: valOrDash(resolvedIp4), mono: true },
                { label: "IPv4 default gateway", value: valOrDash(resolvedGw4), mono: true },
                { label: "IPv4 DNS servers", value: valOrDash(resolvedDns4), mono: true },
                { label: "Physical address (MAC)", value: valOrDash(resolvedMac), mono: true }
            ]
        } else {
            detailsRows = [
                { label: "SSID", value: valOrDash(root.detailsSsid), mono: false },
                { label: "Security type", value: valOrDash(root.detailsSecurity), mono: false },
                { label: "Status", value: "Not connected", mono: false },
                { label: "Interface", value: valOrDash(root.curActiveIface), mono: true },
                { label: "BSSID", value: valOrDash(root.detailsBssid), mono: true }
            ]
        }
    }

    function openWifiDetails(ssid, securityStr, bssidHint, canForget, isActiveConn) {
        if (typeof bridge !== "undefined") bridge.refreshNetworkInterfaces()
        detailsMode = "wifi"
        detailsSsid = ssid || ""
        detailsSecurity = securityStr || ""
        detailsBssid = bssidHint || ""
        detailsIsActiveConn = Boolean(isActiveConn)
        detailsTitle = detailsSsid.length > 0 ? detailsSsid : "Wi-Fi Properties"
        detailsCanForget = Boolean(canForget) && detailsSsid.length > 0
        rebuildWifiDetailsRows()
        detailsPopup.open = true
    }

    function rebuildEthernetDetailsRows(eth) {
        if (!eth) return
        var speedTxt = (eth.speedMbps && eth.speedMbps > 0) ? (eth.speedMbps + " Mbps") : "—"
        detailsRows = [
            { label: "Interface", value: valOrDash(eth.device), mono: true },
            { label: "Status", value: eth.connected ? "Connected" : (eth.carrier || eth.isUsb ? "Disconnected" : "Cable Unplugged"), mono: false },
            { label: "Manufacturer", value: valOrDash(eth.manufacturer), mono: false },
            { label: "Description", value: valOrDash(eth.description), mono: false },
            { label: "Driver version", value: valOrDash(eth.driverVersion), mono: true },
            { label: "Aggregated link speed", value: speedTxt, mono: true },
            { label: "IPv6 address", value: valOrDash(eth.ipv6), mono: true },
            { label: "Link-local IPv6 address", value: valOrDash(eth.ipv6LinkLocal), mono: true },
            { label: "IPv6 default gateway", value: valOrDash(eth.ipv6Gateway), mono: true },
            { label: "IPv6 DNS servers", value: valOrDash(eth.ipv6Dns), mono: true },
            { label: "IPv4 address", value: valOrDash(eth.ip4), mono: true },
            { label: "IPv4 gateway", value: valOrDash(eth.gateway), mono: true },
            { label: "IPv4 DNS servers", value: valOrDash(eth.dns), mono: true },
            { label: "Physical address (MAC)", value: valOrDash(eth.mac), mono: true },
            { label: "Traffic (RX / TX)", value: (eth.rxMb || 0) + " MB / " + (eth.txMb || 0) + " MB", mono: false }
        ]
    }

    function openEthernetDetails(eth) {
        if (!eth) return
        if (typeof bridge !== "undefined") bridge.refreshNetworkInterfaces()
        detailsMode = "ethernet"
        detailsEthDevice = eth.device || ""
        detailsTitle = eth.device + (eth.isUsb ? " (USB)" : "")
        detailsCanForget = false
        rebuildEthernetDetailsRows(eth)
        detailsPopup.open = true
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onWifiDetailsChanged() {
            if (detailsPopup.open && root.detailsMode === "wifi") {
                root.rebuildWifiDetailsRows()
            }
        }
        function onEthernetDevicesChanged() {
            if (detailsPopup.open && root.detailsMode === "ethernet" && root.detailsEthDevice.length > 0) {
                for (var i = 0; i < root.curEthDevices.length; i++) {
                    if (root.curEthDevices[i].device === root.detailsEthDevice) {
                        root.rebuildEthernetDetailsRows(root.curEthDevices[i])
                        break
                    }
                }
            }
        }
    }

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: networkRootPage
    }

    Component {
        id: networkRootPage

        ScrollView {
            id: netRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(netRootScroll.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── Top Connection Slot Selector: Wi-Fi (Left) | Ethernet (Right) ──
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            // Slot 0 (Left): Wi-Fi
            Rectangle {
                id: wifiSlotCard
                objectName: "wifiSlotBtn"
                readonly property bool isSelected: root.activeSlot === 0
                readonly property bool wifiUp: root.curWifiEnabled && root.curConnectedSsid.length > 0
                readonly property color iconTint: wifiUp
                                                  ? root.pal.success
                                                  : (isSelected ? root.acc.primary : root.pal.textSecondary)

                Layout.fillWidth: true
                height: Math.round(62 * Math.max(1.0, Theme.fontScale * 0.94))
                radius: 12
                color: isSelected
                       ? root.acc.selected_tint
                       : (wifiSlotArea.containsMouse ? root.pal.hoverFill : root.pal.bgCard)
                border.color: isSelected ? root.acc.primary : root.pal.borderHairline
                border.width: isSelected ? 2 : 1

                Behavior on color { ColorAnimation { duration: 110 } }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    Rectangle {
                        width: 34
                        height: 34
                        radius: 9
                        color: Qt.rgba(wifiSlotCard.iconTint.r, wifiSlotCard.iconTint.g, wifiSlotCard.iconTint.b, root.isDark ? 0.18 : 0.12)
                        border.color: Qt.rgba(wifiSlotCard.iconTint.r, wifiSlotCard.iconTint.g, wifiSlotCard.iconTint.b, 0.35)
                        border.width: 1

                        Image {
                            width: 18
                            height: 18
                            anchors.centerIn: parent
                            sourceSize: Qt.size(18, 18)
                            fillMode: Image.PreserveAspectFit
                            source: "image://tinexus/"
                                    + root.wifiSignalIcon(wifiSlotCard.wifiUp ? (root.curConnectedBars > 0 ? root.curConnectedBars : 4) : 0)
                                    + "?color=" + encodeURIComponent(wifiSlotCard.iconTint)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 80
                        spacing: 2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Text {
                                text: "Wi-Fi"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: wifiSlotCard.wifiUp
                                width: 7
                                height: 7
                                radius: 3.5
                                color: root.pal.success
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: {
                                if (!root.curWifiEnabled) return "Turned off"
                                if (root.curIsConnecting && root.curConnectingSsid.length > 0) return "Connecting · " + root.curConnectingSsid
                                if (root.curConnectedSsid.length > 0) return root.curConnectedSsid
                                if (root.curWifiNets.length > 0) return root.curWifiNets.length + " available"
                                return root.curActiveIface.length > 0 ? "Not connected" : "No Wi-Fi adapter"
                            }
                            color: wifiSlotCard.isSelected ? root.pal.textPrimary : root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            elide: Text.ElideRight
                        }
                    }
                }

                MouseArea {
                    id: wifiSlotArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.setNetworkSlot(0)
                }
            }

            // Slot 1 (Right): Ethernet
            Rectangle {
                id: ethernetSlotCard
                objectName: "ethernetSlotBtn"
                readonly property bool isSelected: root.activeSlot === 1
                readonly property color iconTint: root.anyEthConnected
                                                  ? root.pal.success
                                                  : (isSelected ? root.acc.primary : root.pal.textSecondary)

                Layout.fillWidth: true
                height: Math.round(62 * Math.max(1.0, Theme.fontScale * 0.94))
                radius: 12
                color: isSelected
                       ? root.acc.selected_tint
                       : (ethSlotArea.containsMouse ? root.pal.hoverFill : root.pal.bgCard)
                border.color: isSelected ? root.acc.primary : root.pal.borderHairline
                border.width: isSelected ? 2 : 1

                Behavior on color { ColorAnimation { duration: 110 } }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    Rectangle {
                        width: 34
                        height: 34
                        radius: 9
                        color: Qt.rgba(ethernetSlotCard.iconTint.r, ethernetSlotCard.iconTint.g, ethernetSlotCard.iconTint.b, root.isDark ? 0.18 : 0.12)
                        border.color: Qt.rgba(ethernetSlotCard.iconTint.r, ethernetSlotCard.iconTint.g, ethernetSlotCard.iconTint.b, 0.35)
                        border.width: 1

                        Image {
                            width: 18
                            height: 18
                            anchors.centerIn: parent
                            sourceSize: Qt.size(18, 18)
                            fillMode: Image.PreserveAspectFit
                            source: "image://tinexus/"
                                    + ((root.anyEthConnected || root.anyEthReady) ? "network-wired-symbolic" : "network-wired-offline-symbolic")
                                    + "?color=" + encodeURIComponent(ethernetSlotCard.iconTint)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 80
                        spacing: 2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Text {
                                text: "Ethernet"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: root.anyEthConnected
                                width: 7
                                height: 7
                                radius: 3.5
                                color: root.pal.success
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: {
                                if (root.anyEthConnected) {
                                    return (root.primaryEth.ip4 && root.primaryEth.ip4.length > 0)
                                           ? root.primaryEth.ip4
                                           : (root.primaryEth.device + " connected")
                                }
                                if (root.anyEthReady) {
                                    return root.primaryEth.isUsb ? "USB tether ready" : "Cable plugged in"
                                }
                                return root.curEthDevices.length > 0 ? "Not connected" : "No wired adapter"
                            }
                            color: ethernetSlotCard.isSelected ? root.pal.textPrimary : root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            elide: Text.ElideRight
                        }
                    }
                }

                MouseArea {
                    id: ethSlotArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.setNetworkSlot(1)
                }
            }
        }

        // ════════════════════════════════════════════════════════════════════
        // AREA A (Slot 0): WI-FI VIEW
        // ════════════════════════════════════════════════════════════════════
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10
            visible: root.activeSlot === 0

            // 1. Master Wi-Fi Toggle Card
            TinexusCard {
                Layout.fillWidth: true
                implicitHeight: Math.round(62 * Math.max(1.0, Theme.fontScale * 0.94))

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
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
                            source: "image://tinexus/"
                                    + (root.curWifiEnabled ? "network-wireless-signal-excellent-symbolic" : "network-wireless-offline-symbolic")
                                    + "?color=" + encodeURIComponent(root.acc.primary)
                        }
                    }

                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        Layout.minimumWidth: 120

                        Text {
                            text: "Wi-Fi"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: !root.curWifiEnabled
                                  ? "Turn on Wi-Fi to view and join wireless networks"
                                  : (root.curActiveIface.length > 0
                                     ? ("Wireless adapter: " + root.curActiveIface)
                                     : (root.curStatusMsg.length > 0 ? root.curStatusMsg : "Scan and connect to wireless networks"))
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    TinexusSwitch {
                        checked: root.curWifiEnabled
                        onToggled: (val) => { if (typeof bridge !== "undefined") bridge.setWifiEnabled(val) }
                    }
                }
            }

            // 2. Current Wi-Fi Connection
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: root.curWifiEnabled && root.curConnectedSsid.length > 0

                Text {
                    text: "Current Connection"
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: Math.round(54 * Math.max(1.0, Theme.fontScale * 0.94))

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        spacing: 12

                        Rectangle {
                            width: 8
                            height: 8
                            radius: 4
                            color: root.pal.success
                        }

                        ColumnLayout {
                            spacing: 2
                            Layout.fillWidth: true
                            Layout.minimumWidth: 100

                            Text {
                                text: root.curConnectedSsid
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: "Connected · " + (root.curIpAddr.length > 0 ? root.curIpAddr : "Active")
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Image {
                            width: 15
                            height: 15
                            sourceSize: Qt.size(15, 15)
                            fillMode: Image.PreserveAspectFit
                            source: "image://tinexus/"
                                    + root.wifiSignalIcon(root.curConnectedBars > 0 ? root.curConnectedBars : 4)
                                    + "?color=" + encodeURIComponent(root.pal.textPrimary)
                        }

                        TinexusButton {
                            text: "Properties"
                            onClicked: root.openWifiDetails(root.curConnectedSsid, "", "", true, true)
                        }

                        TinexusButton {
                            text: "Disconnect"
                            onClicked: if (typeof bridge !== "undefined") bridge.disconnectWifi()
                        }
                    }
                }
            }

            // 3. Available Wi-Fi Networks
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: root.curWifiEnabled

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.rightMargin: 2

                    Text {
                        text: "Available Networks"
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                    }

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        text: root.curIsScanning ? "Scanning..." : "Scan"
                        iconName: "view-refresh-symbolic"
                        enabled: !root.curIsScanning
                        onClicked: if (typeof bridge !== "undefined") bridge.triggerWifiScan()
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
                            model: root.curWifiNets

                            delegate: ColumnLayout {
                                required property var modelData
                                required property int index
                                readonly property bool isRowConnecting: root.curIsConnecting && root.curConnectingSsid === modelData.ssid

                                Layout.fillWidth: true
                                spacing: 0

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: Math.round(44 * Math.max(1.0, Theme.fontScale * 0.94))
                                    radius: 8
                                    color: rowHoverArea.containsMouse ? root.pal.hoverFill : "transparent"

                                    MouseArea {
                                        id: rowHoverArea
                                        anchors.fill: parent
                                        anchors.rightMargin: 44
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (typeof bridge === "undefined" || modelData.connected || isRowConnecting) return
                                            if (modelData.secured && !modelData.saved) {
                                                root.requestWifiPassword(modelData.ssid)
                                            } else {
                                                bridge.connectWifi(modelData.ssid, "")
                                            }
                                        }
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 10

                                        Image {
                                            width: 15
                                            height: 15
                                            sourceSize: Qt.size(15, 15)
                                            fillMode: Image.PreserveAspectFit
                                            source: "image://tinexus/"
                                                    + root.wifiSignalIcon(modelData.bars)
                                                    + "?color=" + encodeURIComponent(modelData.connected ? root.acc.primary : root.pal.textPrimary)
                                        }

                                        Text {
                                            text: modelData.ssid.length > 0 ? modelData.ssid : "<Hidden Network>"
                                            textFormat: Text.PlainText
                                            color: root.pal.textPrimary
                                            font.pixelSize: Theme.sp(13)
                                            font.weight: modelData.connected ? Font.DemiBold : Font.Normal
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 90
                                            elide: Text.ElideRight
                                        }

                                        Rectangle {
                                            visible: isRowConnecting || (Boolean(modelData.saved) && !modelData.connected)
                                            height: 20
                                            width: tagTxt.implicitWidth + 12
                                            radius: 10
                                            color: root.acc.selected_tint
                                            border.color: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, 0.35)
                                            border.width: 1

                                            Text {
                                                id: tagTxt
                                                anchors.centerIn: parent
                                                text: isRowConnecting ? "Connecting..." : "Saved"
                                                color: root.acc.primary
                                                font.pixelSize: Theme.sp(10)
                                                font.weight: Font.Medium
                                            }
                                        }

                                        Image {
                                            visible: Boolean(modelData.secured)
                                            width: 12
                                            height: 12
                                            sourceSize: Qt.size(12, 12)
                                            fillMode: Image.PreserveAspectFit
                                            opacity: 0.72
                                            source: "image://tinexus/changes-prevent-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                        }

                                        TinexusButton {
                                            text: modelData.connected ? "Connected" : "Connect"
                                            iconName: modelData.connected ? "emblem-ok-symbolic" : ""
                                            visible: rowHoverArea.containsMouse || modelData.connected
                                            enabled: !modelData.connected && !isRowConnecting
                                            onClicked: {
                                                if (typeof bridge === "undefined") return
                                                if (modelData.secured && !modelData.saved) {
                                                    root.requestWifiPassword(modelData.ssid)
                                                } else {
                                                    bridge.connectWifi(modelData.ssid, "")
                                                }
                                            }
                                        }

                                        Rectangle {
                                            width: 24
                                            height: 24
                                            radius: 12
                                            color: rowInfoArea.containsMouse ? root.pal.hoverFill : "transparent"
                                            border.color: root.pal.borderHairline
                                            border.width: 1

                                            Image {
                                                width: 12
                                                height: 12
                                                anchors.centerIn: parent
                                                sourceSize: Qt.size(12, 12)
                                                fillMode: Image.PreserveAspectFit
                                                source: "image://tinexus/dialog-information-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                            }

                                            MouseArea {
                                                id: rowInfoArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    root.openWifiDetails(
                                                        modelData.ssid,
                                                        modelData.securityType || (modelData.secured ? "Secured" : "Open"),
                                                        modelData.bssid || "",
                                                        Boolean(modelData.saved || modelData.connected),
                                                        Boolean(modelData.connected))
                                                }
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
                                    visible: index < root.curWifiNets.length - 1
                                }
                            }
                        }

                        // Empty scan state
                        ColumnLayout {
                            visible: root.curWifiNets.length === 0
                            Layout.fillWidth: true
                            Layout.margins: 16
                            spacing: 4

                            Text {
                                text: root.curStatusMsg === "No Wi-Fi Hardware Detected"
                                      ? "No Wi-Fi hardware detected"
                                      : "No wireless networks found nearby"
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(12)
                                font.weight: Font.Medium
                                Layout.alignment: Qt.AlignHCenter
                            }

                            Text {
                                text: root.curIsScanning
                                      ? "Searching nearby channels..."
                                      : "Click Scan to refresh nearby access points or join manually."
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                Layout.alignment: Qt.AlignHCenter
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.leftMargin: 12
                            Layout.rightMargin: 12
                            height: 1
                            color: root.pal.borderSubtle
                        }

                        Item {
                            Layout.fillWidth: true
                            height: 40

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 8

                                Text {
                                    text: "Join a hidden or unlisted network"
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                TinexusButton {
                                    text: "Other Network..."
                                    onClicked: root.requestWifiPassword("")
                                }
                            }
                        }
                    }
                }
            }

            // 4. Saved Wi-Fi Networks
            TinexusCard {
                Layout.fillWidth: true
                visible: root.curWifiEnabled && root.curSavedWifiNets.length > 0
                implicitHeight: savedNavCol.implicitHeight

                ColumnLayout {
                    id: savedNavCol
                    anchors.fill: parent
                    spacing: 0

                    TinexusNavRow {
                        title: qsTr("Saved Networks")
                        subtitle: qsTr("Manage previously joined Wi-Fi profiles")
                        iconName: "network-wireless-signal-good-symbolic"
                        iconColor: root.acc.primary
                        valueText: qsTr("%1 saved").arg(root.curSavedWifiNets.length)
                        isFirst: true
                        isLast: true
                        showSeparator: false
                        onClicked: pageStack.pushSubPage(savedNetworksSubPage)
                    }
                }
            }
        }

        // ════════════════════════════════════════════════════════════════════
        // AREA B (Slot 1): ETHERNET VIEW
        // ════════════════════════════════════════════════════════════════════
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10
            visible: root.activeSlot === 1

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                Layout.rightMargin: 2
                Layout.topMargin: 2

                Text {
                    text: "Wired Connections"
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                }

                Item { Layout.fillWidth: true }

                TinexusButton {
                    text: "Refresh"
                    iconName: "view-refresh-symbolic"
                    onClicked: if (typeof bridge !== "undefined") bridge.refreshNetworkInterfaces()
                }
            }

            TinexusCard {
                visible: root.curEthDevices.length === 0
                Layout.fillWidth: true
                implicitHeight: emptyEthCol.implicitHeight + 36

                ColumnLayout {
                    id: emptyEthCol
                    anchors.centerIn: parent
                    width: parent.width - 32
                    spacing: 8

                    Image {
                        width: 28
                        height: 28
                        sourceSize: Qt.size(28, 28)
                        Layout.alignment: Qt.AlignHCenter
                        fillMode: Image.PreserveAspectFit
                        source: "image://tinexus/network-wired-offline-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                    }

                    Text {
                        text: "No Ethernet adapters detected"
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(13)
                        font.weight: Font.Medium
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Text {
                        text: "Connect an Ethernet cable or USB tethering device to manage wired networking."
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(11)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            Repeater {
                model: root.curEthDevices

                delegate: TinexusCard {
                    required property var modelData
                    readonly property bool isUp: Boolean(modelData.connected)
                    readonly property bool hasLink: Boolean(modelData.carrier || modelData.isUsb)
                    readonly property color stTint: isUp ? root.pal.success : (hasLink ? root.pal.warning : root.pal.textSecondary)

                    Layout.fillWidth: true
                    implicitHeight: ethCardCol.implicitHeight

                    ColumnLayout {
                        id: ethCardCol
                        anchors.fill: parent
                        spacing: 0

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(62 * Math.max(1.0, Theme.fontScale * 0.94))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                Rectangle {
                                    width: 34
                                    height: 34
                                    radius: 9
                                    color: Qt.rgba(stTint.r, stTint.g, stTint.b, root.isDark ? 0.16 : 0.12)
                                    border.color: Qt.rgba(stTint.r, stTint.g, stTint.b, 0.35)
                                    border.width: 1

                                    Image {
                                        width: 18
                                        height: 18
                                        anchors.centerIn: parent
                                        sourceSize: Qt.size(18, 18)
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://tinexus/"
                                                + ((isUp || hasLink) ? "network-wired-symbolic" : "network-wired-offline-symbolic")
                                                + "?color=" + encodeURIComponent(stTint)
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 120
                                    spacing: 2

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.device + (modelData.isUsb ? " (USB Tethering)" : "")
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: {
                                            if (isUp) {
                                                var spd = (modelData.speedMbps && modelData.speedMbps > 0) ? (" · " + modelData.speedMbps + " Mbps") : ""
                                                var prof = (modelData.connection && modelData.connection.length > 0) ? (" · " + modelData.connection) : ""
                                                return "Connected" + spd + prof
                                            }
                                            if (hasLink) {
                                                return (modelData.isUsb ? "USB tether ready" : "Cable plugged in") + " · Disconnected"
                                            }
                                            return modelData.managed === false ? "Unmanaged interface" : "Cable unplugged"
                                        }
                                        color: isUp ? root.pal.success : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                        elide: Text.ElideRight
                                    }
                                }

                                TinexusButton {
                                    text: "Properties"
                                    onClicked: root.openEthernetDetails(modelData)
                                }

                                TinexusButton {
                                    text: isUp ? "Disconnect" : "Connect"
                                    primary: !isUp
                                    enabled: isUp || hasLink || modelData.managed === false
                                    onClicked: {
                                        if (typeof bridge === "undefined") return
                                        if (isUp) bridge.disconnectEthernet(modelData.device)
                                        else bridge.connectEthernet(modelData.device)
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.leftMargin: 16
                            Layout.rightMargin: 16
                            height: 1
                            color: root.pal.borderSubtle
                        }

                        Item {
                            Layout.fillWidth: true
                            height: Math.round(38 * Math.max(1.0, Theme.fontScale * 0.92))

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 16

                                Text {
                                    text: "IPv4: " + ((modelData.ip4 && modelData.ip4.length > 0) ? modelData.ip4 : "—")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    elide: Text.ElideRight
                                }

                                Text {
                                    visible: pageColumn.width >= 500
                                    text: "MAC: " + ((modelData.mac && modelData.mac.length > 0) ? modelData.mac : "—")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    elide: Text.ElideRight
                                }

                                Item { Layout.fillWidth: true }

                                Text {
                                    visible: modelData.gateway && modelData.gateway.length > 0
                                    text: "Gateway: " + modelData.gateway
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }

        // ════════════════════════════════════════════════════════════════════
        // PROXY (System-wide — visible in both Wi-Fi and Ethernet slots)
        // ════════════════════════════════════════════════════════════════════
        Text {
            text: qsTr("Proxy")
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 6
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: proxyNavCol.implicitHeight

            ColumnLayout {
                id: proxyNavCol
                anchors.fill: parent
                spacing: 0

                TinexusNavRow {
                    objectName: "proxyNavRow"
                    title: qsTr("Network Proxy")
                    subtitle: qsTr("HTTP and HTTPS proxy for APT, updater, and apps")
                    iconName: "preferences-system-network-symbolic"
                    iconColor: root.curProxyMode === "manual" ? root.pal.success : root.acc.primary
                    valueText: root.proxySummaryText
                    isFirst: true
                    isLast: true
                    showSeparator: false
                    onClicked: root.openProxySubPage()
                }
            }
        }

        Item { Layout.preferredHeight: 14 }
    }
        }
    }

    // ── Subpage: Network Proxy ─────────────────────────────────────────────
    Component {
        id: proxySubPage

        ScrollView {
            id: proxyScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Network Proxy")

            property string draftMode: root.curProxyMode
            property string draftHttpHost: root.curProxyHttpHost
            property string draftHttpPort: root.curProxyHttpPort
            property string draftHttpsHost: root.curProxyHttpsHost
            property string draftHttpsPort: root.curProxyHttpsPort
            property string draftBypass: root.curProxyBypass
            property bool _syncingDraft: false

            readonly property bool isManual: draftMode === "manual"
            readonly property bool hasUnsavedChanges: {
                if (draftMode !== root.curProxyMode) return true
                if (!isManual) return false
                return draftHttpHost.trim() !== root.curProxyHttpHost.trim()
                       || draftHttpPort.trim() !== root.curProxyHttpPort.trim()
                       || draftHttpsHost.trim() !== root.curProxyHttpsHost.trim()
                       || draftHttpsPort.trim() !== root.curProxyHttpsPort.trim()
                       || draftBypass.trim() !== root.curProxyBypass.trim()
            }

            function clearTestFeedback() {
                if (_syncingDraft) return
                if (typeof bridge !== "undefined") bridge.clearProxyTestResult()
            }

            onDraftModeChanged: clearTestFeedback()
            onDraftHttpHostChanged: clearTestFeedback()
            onDraftHttpPortChanged: clearTestFeedback()
            onDraftHttpsHostChanged: clearTestFeedback()
            onDraftHttpsPortChanged: clearTestFeedback()
            onDraftBypassChanged: clearTestFeedback()

            function syncDraftFromBridge() {
                _syncingDraft = true
                draftMode = root.curProxyMode
                draftHttpHost = root.curProxyHttpHost
                draftHttpPort = root.curProxyHttpPort
                draftHttpsHost = root.curProxyHttpsHost
                draftHttpsPort = root.curProxyHttpsPort
                draftBypass = root.curProxyBypass
                if (httpHostInput) httpHostInput.text = draftHttpHost
                if (httpPortInput) httpPortInput.text = draftHttpPort
                if (httpsHostInput) httpsHostInput.text = draftHttpsHost
                if (httpsPortInput) httpsPortInput.text = draftHttpsPort
                if (bypassInput) bypassInput.text = draftBypass
                _syncingDraft = false
            }

            Connections {
                target: (typeof bridge !== "undefined") ? bridge : null
                function onProxyStateChanged() {
                    proxyScroll.syncDraftFromBridge()
                }
            }

            ColumnLayout {
                id: proxyCol
                width: Math.max(300, Math.min(proxyScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { Layout.preferredHeight: 2 }

                // Mode selector row with compact inset segmented control (Off / Manual)
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: modeSettingRow.implicitHeight + 16

                    RowLayout {
                        id: modeSettingRow
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 14
                        anchors.topMargin: 8
                        anchors.bottomMargin: 8
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                            spacing: 2

                            Text {
                                text: qsTr("Proxy Mode")
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            Text {
                                text: proxyScroll.isManual
                                      ? qsTr("Route network requests through the servers below")
                                      : qsTr("Connect directly without a system proxy")
                                color: root.pal.textSecondary
                                font.pixelSize: Theme.sp(11)
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }

                        Rectangle {
                            id: modeTrack
                            readonly property int segW: Math.round(78 * Math.max(1.0, Theme.fontScale * 0.92))
                            readonly property int segH: Math.round(28 * Math.max(1.0, Theme.fontScale * 0.92))
                            readonly property bool reduceMotion: (typeof bridge !== "undefined" && bridge.reducedMotion === true)

                            Layout.preferredWidth: segW * 2 + 6
                            Layout.preferredHeight: segH + 6
                            radius: 8
                            color: root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.06)
                            border.color: root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.07)
                            border.width: 1

                            // Sliding elevated active thumb
                            Rectangle {
                                id: modeThumb
                                x: proxyScroll.isManual ? (modeTrack.segW + 3) : 3
                                y: 3
                                width: modeTrack.segW
                                height: modeTrack.segH
                                radius: 6
                                color: root.isDark ? "#38383C" : "#FFFFFF"
                                border.color: root.isDark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.09)
                                border.width: 1

                                Behavior on x {
                                    enabled: !modeTrack.reduceMotion
                                    NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                                }
                            }

                            Row {
                                anchors.fill: parent
                                anchors.margins: 3
                                spacing: 0

                                Item {
                                    id: offModeBtn
                                    objectName: "proxyModeOffBtn"
                                    width: modeTrack.segW
                                    height: modeTrack.segH
                                    activeFocusOnTab: true
                                    Accessible.role: Accessible.RadioButton
                                    Accessible.name: qsTr("Proxy Off")

                                    Keys.onReturnPressed: (event) => { proxyScroll.draftMode = "off"; event.accepted = true }
                                    Keys.onEnterPressed: (event) => { proxyScroll.draftMode = "off"; event.accepted = true }
                                    Keys.onSpacePressed: (event) => { proxyScroll.draftMode = "off"; event.accepted = true }
                                    Keys.onRightPressed: (event) => { proxyScroll.draftMode = "manual"; manualModeBtn.forceActiveFocus(); event.accepted = true }

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 6
                                        color: (offModeArea.containsMouse && proxyScroll.isManual)
                                               ? (root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04))
                                               : "transparent"
                                        border.color: offModeBtn.activeFocus ? root.acc.focus_ring : "transparent"
                                        border.width: offModeBtn.activeFocus ? 2 : 0
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: qsTr("Off")
                                        color: !proxyScroll.isManual ? root.pal.textPrimary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                        font.weight: !proxyScroll.isManual ? Font.DemiBold : Font.Medium
                                    }

                                    MouseArea {
                                        id: offModeArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: proxyScroll.draftMode = "off"
                                    }
                                }

                                Item {
                                    id: manualModeBtn
                                    objectName: "proxyModeManualBtn"
                                    width: modeTrack.segW
                                    height: modeTrack.segH
                                    activeFocusOnTab: true
                                    Accessible.role: Accessible.RadioButton
                                    Accessible.name: qsTr("Manual Proxy")

                                    Keys.onReturnPressed: (event) => { proxyScroll.draftMode = "manual"; event.accepted = true }
                                    Keys.onEnterPressed: (event) => { proxyScroll.draftMode = "manual"; event.accepted = true }
                                    Keys.onSpacePressed: (event) => { proxyScroll.draftMode = "manual"; event.accepted = true }
                                    Keys.onLeftPressed: (event) => { proxyScroll.draftMode = "off"; offModeBtn.forceActiveFocus(); event.accepted = true }

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 6
                                        color: (manualModeArea.containsMouse && !proxyScroll.isManual)
                                               ? (root.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04))
                                               : "transparent"
                                        border.color: manualModeBtn.activeFocus ? root.acc.focus_ring : "transparent"
                                        border.width: manualModeBtn.activeFocus ? 2 : 0
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: qsTr("Manual")
                                        color: proxyScroll.isManual ? root.pal.textPrimary : root.pal.textSecondary
                                        font.pixelSize: Theme.sp(12)
                                        font.weight: proxyScroll.isManual ? Font.DemiBold : Font.Medium
                                    }

                                    MouseArea {
                                        id: manualModeArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: proxyScroll.draftMode = "manual"
                                    }
                                }
                            }
                        }
                    }
                }

                // Manual Proxy Endpoints
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    visible: proxyScroll.isManual

                    Text {
                        text: qsTr("Proxy Servers")
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(12)
                        font.weight: Font.DemiBold
                        Layout.leftMargin: 4
                    }

                    TinexusCard {
                        Layout.fillWidth: true
                        implicitHeight: serversCol.implicitHeight + 28

                        ColumnLayout {
                            id: serversCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            // HTTP row
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Text {
                                    text: qsTr("HTTP Proxy")
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(12)
                                    font.weight: Font.Medium
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 34
                                        radius: 7
                                        color: root.pal.inputBg
                                        border.color: httpHostInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                                        border.width: httpHostInput.activeFocus ? 2 : 1

                                        TextInput {
                                            id: httpHostInput
                                            objectName: "proxyHttpHostInput"
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            verticalAlignment: TextInput.AlignVCenter
                                            font.pixelSize: Theme.sp(12)
                                            color: root.pal.textPrimary
                                            clip: true
                                            selectByMouse: true
                                            text: proxyScroll.draftHttpHost
                                            onTextEdited: proxyScroll.draftHttpHost = text
                                            KeyNavigation.tab: httpPortInput
                                            Accessible.role: Accessible.EditableText
                                            Accessible.name: qsTr("HTTP proxy host")

                                            Text {
                                                anchors.fill: parent
                                                verticalAlignment: Text.AlignVCenter
                                                text: qsTr("proxy.example.edu or 10.0.0.1")
                                                color: root.pal.textSecondary
                                                font.pixelSize: Theme.sp(12)
                                                visible: !httpHostInput.text && !httpHostInput.activeFocus
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.preferredWidth: 104
                                        Layout.preferredHeight: 34
                                        radius: 7
                                        color: root.pal.inputBg
                                        border.color: httpPortInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                                        border.width: httpPortInput.activeFocus ? 2 : 1

                                        TextInput {
                                            id: httpPortInput
                                            objectName: "proxyHttpPortInput"
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            verticalAlignment: TextInput.AlignVCenter
                                            font.pixelSize: Theme.sp(12)
                                            color: root.pal.textPrimary
                                            clip: true
                                            selectByMouse: true
                                            maximumLength: 5
                                            inputMethodHints: Qt.ImhDigitsOnly
                                            text: proxyScroll.draftHttpPort
                                            onTextEdited: proxyScroll.draftHttpPort = text
                                            KeyNavigation.tab: httpsHostInput
                                            Accessible.role: Accessible.EditableText
                                            Accessible.name: qsTr("HTTP proxy port")

                                            Text {
                                                anchors.fill: parent
                                                verticalAlignment: Text.AlignVCenter
                                                text: qsTr("Port")
                                                color: root.pal.textSecondary
                                                font.pixelSize: Theme.sp(12)
                                                visible: !httpPortInput.text && !httpPortInput.activeFocus
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.pal.borderSubtle }

                            // HTTPS row
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true

                                    Text {
                                        text: qsTr("HTTPS Proxy")
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(12)
                                        font.weight: Font.Medium
                                    }

                                    Item { Layout.fillWidth: true }

                                    Text {
                                        id: copyHttpLink
                                        text: qsTr("Use HTTP proxy")
                                        color: root.acc.primary
                                        font.pixelSize: Theme.sp(11)
                                        font.weight: Font.Medium
                                        visible: proxyScroll.draftHttpHost.length > 0 || proxyScroll.draftHttpPort.length > 0
                                        activeFocusOnTab: visible
                                        Accessible.role: Accessible.Link
                                        Accessible.name: qsTr("Copy HTTP proxy host and port to HTTPS proxy")
                                        Keys.onReturnPressed: (event) => {
                                            httpsHostInput.text = httpHostInput.text
                                            httpsPortInput.text = httpPortInput.text
                                            proxyScroll.draftHttpsHost = httpHostInput.text
                                            proxyScroll.draftHttpsPort = httpPortInput.text
                                            event.accepted = true
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                httpsHostInput.text = httpHostInput.text
                                                httpsPortInput.text = httpPortInput.text
                                                proxyScroll.draftHttpsHost = httpHostInput.text
                                                proxyScroll.draftHttpsPort = httpPortInput.text
                                            }
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 34
                                        radius: 7
                                        color: root.pal.inputBg
                                        border.color: httpsHostInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                                        border.width: httpsHostInput.activeFocus ? 2 : 1

                                        TextInput {
                                            id: httpsHostInput
                                            objectName: "proxyHttpsHostInput"
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            verticalAlignment: TextInput.AlignVCenter
                                            font.pixelSize: Theme.sp(12)
                                            color: root.pal.textPrimary
                                            clip: true
                                            selectByMouse: true
                                            text: proxyScroll.draftHttpsHost
                                            onTextEdited: proxyScroll.draftHttpsHost = text
                                            KeyNavigation.tab: httpsPortInput
                                            Accessible.role: Accessible.EditableText
                                            Accessible.name: qsTr("HTTPS proxy host")

                                            Text {
                                                anchors.fill: parent
                                                verticalAlignment: Text.AlignVCenter
                                                text: qsTr("proxy.example.edu or 10.0.0.1")
                                                color: root.pal.textSecondary
                                                font.pixelSize: Theme.sp(12)
                                                visible: !httpsHostInput.text && !httpsHostInput.activeFocus
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.preferredWidth: 104
                                        Layout.preferredHeight: 34
                                        radius: 7
                                        color: root.pal.inputBg
                                        border.color: httpsPortInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                                        border.width: httpsPortInput.activeFocus ? 2 : 1

                                        TextInput {
                                            id: httpsPortInput
                                            objectName: "proxyHttpsPortInput"
                                            anchors.fill: parent
                                            anchors.leftMargin: 10
                                            anchors.rightMargin: 10
                                            verticalAlignment: TextInput.AlignVCenter
                                            font.pixelSize: Theme.sp(12)
                                            color: root.pal.textPrimary
                                            clip: true
                                            selectByMouse: true
                                            maximumLength: 5
                                            inputMethodHints: Qt.ImhDigitsOnly
                                            text: proxyScroll.draftHttpsPort
                                            onTextEdited: proxyScroll.draftHttpsPort = text
                                            KeyNavigation.tab: bypassInput
                                            Accessible.role: Accessible.EditableText
                                            Accessible.name: qsTr("HTTPS proxy port")

                                            Text {
                                                anchors.fill: parent
                                                verticalAlignment: Text.AlignVCenter
                                                text: qsTr("Port")
                                                color: root.pal.textSecondary
                                                font.pixelSize: Theme.sp(12)
                                                visible: !httpsPortInput.text && !httpsPortInput.activeFocus
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.pal.borderSubtle }

                            // Bypass list
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Text {
                                    text: qsTr("Bypass List")
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(12)
                                    font.weight: Font.Medium
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 34
                                    radius: 7
                                    color: root.pal.inputBg
                                    border.color: bypassInput.activeFocus ? root.acc.focus_ring : root.pal.borderHairline
                                    border.width: bypassInput.activeFocus ? 2 : 1

                                    TextInput {
                                        id: bypassInput
                                        objectName: "proxyBypassInput"
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        verticalAlignment: TextInput.AlignVCenter
                                        font.pixelSize: Theme.sp(12)
                                        color: root.pal.textPrimary
                                        clip: true
                                        selectByMouse: true
                                        text: proxyScroll.draftBypass
                                        onTextEdited: proxyScroll.draftBypass = text
                                        Accessible.role: Accessible.EditableText
                                        Accessible.name: qsTr("Proxy bypass hosts")

                                        Text {
                                            anchors.fill: parent
                                            verticalAlignment: Text.AlignVCenter
                                            text: qsTr("intranet.example.edu,10.0.0.5")
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(12)
                                            visible: !bypassInput.text && !bypassInput.activeFocus
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("localhost, 127.0.0.1, and ::1 are always bypassed in addition to entries here. Comma-separated exact hostnames and IP addresses only (no .domain, *, or /24 because APT applies DIRECT only to exact hosts).")
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                }

                // Inline Validation Error
                Rectangle {
                    Layout.fillWidth: true
                    visible: root.curProxyValidationErr.length > 0
                    radius: 9
                    color: Qt.rgba(root.pal.error.r, root.pal.error.g, root.pal.error.b, root.isDark ? 0.16 : 0.10)
                    border.color: Qt.rgba(root.pal.error.r, root.pal.error.g, root.pal.error.b, 0.40)
                    border.width: 1
                    implicitHeight: valErrText.implicitHeight + 18

                    Text {
                        id: valErrText
                        anchors.fill: parent
                        anchors.margins: 9
                        text: root.curProxyValidationErr
                        textFormat: Text.PlainText
                        color: root.pal.error
                        font.pixelSize: Theme.sp(11)
                        font.weight: Font.Medium
                        wrapMode: Text.WordWrap
                    }
                }

                // Actions: Test Connection + Apply
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    TinexusButton {
                        objectName: "proxyTestBtn"
                        text: root.curProxyTesting ? qsTr("Testing…") : qsTr("Test Connection")
                        enabled: proxyScroll.isManual && !root.curProxyTesting && !root.curProxyApplying
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.testProxyConnection(
                                    proxyScroll.draftMode,
                                    proxyScroll.draftHttpHost,
                                    proxyScroll.draftHttpPort,
                                    proxyScroll.draftHttpsHost,
                                    proxyScroll.draftHttpsPort,
                                    proxyScroll.draftBypass)
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        objectName: "proxyApplyBtn"
                        text: root.curProxyApplying ? qsTr("Applying…") : qsTr("Apply")
                        primary: true
                        enabled: proxyScroll.hasUnsavedChanges && !root.curProxyApplying && !root.curProxyTesting
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.applyProxyConfig(
                                    proxyScroll.draftMode,
                                    proxyScroll.draftHttpHost,
                                    proxyScroll.draftHttpPort,
                                    proxyScroll.draftHttpsHost,
                                    proxyScroll.draftHttpsPort,
                                    proxyScroll.draftBypass)
                            }
                        }
                    }
                }

                // Test result banner (shows exact host tested; never shown in Off mode)
                Rectangle {
                    id: testResultBanner
                    Layout.fillWidth: true
                    visible: proxyScroll.isManual && root.curProxyTestResult.length > 0
                    radius: 9
                    readonly property color tone: root.curProxyTesting
                                                  ? root.acc.primary
                                                  : (root.curProxyTestOk ? root.pal.success : root.pal.error)
                    color: Qt.rgba(tone.r, tone.g, tone.b, root.isDark ? 0.14 : 0.09)
                    border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.36)
                    border.width: 1
                    implicitHeight: testResRow.implicitHeight + 18

                    RowLayout {
                        id: testResRow
                        anchors.fill: parent
                        anchors.margins: 9
                        spacing: 8

                        Image {
                            Layout.preferredWidth: 14
                            Layout.preferredHeight: 14
                            sourceSize: Qt.size(28, 28)
                            fillMode: Image.PreserveAspectFit
                            Layout.alignment: Qt.AlignTop
                            source: "image://tinexus/"
                                    + (root.curProxyTesting
                                       ? "dialog-information-symbolic"
                                       : (root.curProxyTestOk ? "emblem-ok-symbolic" : "dialog-warning-symbolic"))
                                    + "?color=" + encodeURIComponent(testResultBanner.tone)
                            Accessible.ignored: true
                        }

                        Text {
                            Layout.fillWidth: true
                            text: root.curProxyTestResult
                            textFormat: Text.PlainText
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // Apply status banner
                Rectangle {
                    Layout.fillWidth: true
                    visible: root.curProxyStatusMsg.length > 0
                    radius: 9
                    color: root.pal.bgCard
                    border.color: root.pal.borderHairline
                    border.width: 1
                    implicitHeight: applyMsgText.implicitHeight + 18

                    Text {
                        id: applyMsgText
                        anchors.fill: parent
                        anchors.margins: 9
                        text: root.curProxyStatusMsg
                        textFormat: Text.PlainText
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(11)
                        wrapMode: Text.WordWrap
                    }
                }

                // Honest Notes / Limitations
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: notesCol.implicitHeight + 24

                    ColumnLayout {
                        id: notesCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 6

                        RowLayout {
                            spacing: 6

                            Image {
                                Layout.preferredWidth: 14
                                Layout.preferredHeight: 14
                                sourceSize: Qt.size(28, 28)
                                fillMode: Image.PreserveAspectFit
                                source: "image://tinexus/dialog-information-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                                Accessible.ignored: true
                            }

                            Text {
                                text: qsTr("How system proxy applies")
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(12)
                                font.weight: Font.DemiBold
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("• Test Connection checks typed values before Apply against %1.").arg(root.curProxyTestHost)
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("• Authenticated proxies are not supported yet.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("• Automatic time sync (NTP) cannot use an HTTP proxy.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("• APT, Updater, and PackageKit apply immediately (unless a PackageKit transaction is running). Running apps—and turning Proxy Off—keep previous proxy variables until restarted or you log out and back in.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("• Firefox (with default \"Use system proxy settings\") and Chrome use these settings for newly launched windows.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Item { Layout.preferredHeight: 14 }
            }
        }
    }

    // ── Subpage: Saved Wi-Fi Networks ──────────────────────────────────────
    Component {
        id: savedNetworksSubPage

        ScrollView {
            id: savedNetScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Saved Networks")

            ColumnLayout {
                width: Math.max(300, Math.min(savedNetScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { Layout.preferredHeight: 2 }

                Text {
                    text: qsTr("Known Wi-Fi Profiles")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: savedSubCol.implicitHeight

                    ColumnLayout {
                        id: savedSubCol
                        anchors.fill: parent
                        spacing: 0

                        Text {
                            visible: root.curSavedWifiNets.length === 0
                            text: qsTr("No saved Wi-Fi networks yet.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(12)
                            Layout.margins: 16
                        }

                        Repeater {
                            model: root.curSavedWifiNets

                            delegate: Item {
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                height: Math.round(48 * Math.max(1.0, Theme.fontScale * 0.94))

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Image {
                                        width: 15
                                        height: 15
                                        sourceSize: Qt.size(30, 30)
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://tinexus/"
                                                + (modelData.connected ? "emblem-ok-symbolic" : "network-wireless-signal-good-symbolic")
                                                + "?color=" + encodeURIComponent(modelData.connected ? root.pal.success : root.pal.textSecondary)
                                    }

                                    Text {
                                        text: modelData.name
                                        textFormat: Text.PlainText
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: modelData.connected ? Font.DemiBold : Font.Normal
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                    }

                                    TinexusButton {
                                        visible: !modelData.connected
                                        text: qsTr("Connect")
                                        onClicked: if (typeof bridge !== "undefined") bridge.connectWifi(modelData.name, "")
                                    }

                                    TinexusButton {
                                        text: qsTr("Forget")
                                        iconName: "window-close-symbolic"
                                        onClicked: if (typeof bridge !== "undefined") bridge.forgetWifi(modelData.name)
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 16
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: root.pal.borderSubtle
                                    visible: index < root.curSavedWifiNets.length - 1
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Scrollable Network Properties Popup (All Dynamic Hardware & IP Fields)
    BaseModal {
        id: detailsPopup
        open: false
        cardWidth: Math.min(500, Math.max(320, width - 36))
        cardHeight: Math.min(440, Math.max(260, height - 40))
        onCloseRequested: detailsPopup.open = false

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Image {
                    width: 17
                    height: 17
                    sourceSize: Qt.size(17, 17)
                    fillMode: Image.PreserveAspectFit
                    source: "image://tinexus/"
                            + (root.detailsMode === "ethernet" ? "network-wired-symbolic" : "network-wireless-signal-excellent-symbolic")
                            + "?color=" + encodeURIComponent(root.acc.primary)
                }

                Text {
                    text: root.detailsTitle.length > 0 ? (root.detailsTitle + " — Properties") : "Network Properties"
                    color: root.pal.textPrimary
                    font.pixelSize: Theme.sp(14)
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Rectangle {
                    width: 24
                    height: 24
                    radius: 12
                    color: detailsCloseArea.containsMouse ? root.pal.hoverFill : "transparent"

                    Image {
                        width: 11
                        height: 11
                        anchors.centerIn: parent
                        sourceSize: Qt.size(11, 11)
                        fillMode: Image.PreserveAspectFit
                        source: "image://tinexus/window-close-symbolic?color=" + encodeURIComponent(root.pal.textSecondary)
                    }

                    MouseArea {
                        id: detailsCloseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: detailsPopup.open = false
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    Repeater {
                        model: root.detailsRows

                        delegate: Item {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            implicitHeight: Math.max(30, propRowLayout.implicitHeight + 10)
                            height: implicitHeight

                            RowLayout {
                                id: propRowLayout
                                anchors.fill: parent
                                anchors.topMargin: 5
                                anchors.bottomMargin: 5
                                spacing: 12

                                Text {
                                    text: modelData.label
                                    color: root.pal.textSecondary
                                    font.pixelSize: Theme.sp(11)
                                    Layout.preferredWidth: Math.min(200, Math.round(detailsPopup.cardWidth * 0.42))
                                    wrapMode: Text.WordWrap
                                    Layout.alignment: Qt.AlignTop
                                }

                                Text {
                                    text: modelData.value
                                    textFormat: Text.PlainText
                                    color: root.pal.textPrimary
                                    font.pixelSize: Theme.sp(11)
                                    font.weight: Font.Medium
                                    font.family: modelData.mono ? "monospace" : "Inter"
                                    horizontalAlignment: Text.AlignRight
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignTop
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.pal.borderSubtle
                                visible: index < root.detailsRows.length - 1
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                TinexusButton {
                    visible: root.detailsCanForget && root.detailsSsid.length > 0
                    text: "Forget Network"
                    destructive: true
                    iconName: "window-close-symbolic"
                    onClicked: {
                        if (typeof bridge !== "undefined" && root.detailsSsid.length > 0) {
                            bridge.forgetWifi(root.detailsSsid)
                        }
                        detailsPopup.open = false
                    }
                }

                Item { Layout.fillWidth: true }

                TinexusButton {
                    text: "Done"
                    primary: true
                    onClicked: detailsPopup.open = false
                }
            }
        }
    }
}
