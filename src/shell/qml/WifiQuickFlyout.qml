// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// WifiQuickFlyout.qml — Flagship Control Center Wi-Fi Flyout with JellyFluid
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 336
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool wifiOn: typeof bridge !== "undefined" && bridge.wifiEnabled
    readonly property bool wifiConn: typeof bridge !== "undefined" && bridge.wifiConnected && bridge.connectedSsid.length > 0
    readonly property bool ethConnected: typeof bridge !== "undefined" && bridge.ethernetConnected
    readonly property bool isConnecting: typeof bridge !== "undefined" && bridge.wifiConnecting

    property string passwordTargetSsid: ""
    property string passwordText: ""
    property bool showPassword: false
    property bool joinOtherOpen: false
    property string hiddenSsidText: ""
    property string hiddenPassText: ""
    signal nearbyCredentialsCleared()

    function clearHiddenCredentials() {
        root.hiddenSsidText = ""
        root.hiddenPassText = ""
        if (hiddenSsidInput) hiddenSsidInput.text = ""
        if (hiddenPassInput) hiddenPassInput.text = ""
    }

    function clearNearbyCredentials() {
        root.passwordTargetSsid = ""
        root.passwordText = ""
        root.showPassword = false
        root.nearbyCredentialsCleared()
    }

    function clearAllCredentials() {
        clearNearbyCredentials()
        clearHiddenCredentials()
    }

    readonly property var nearbyNetworks: {
        if (typeof bridge === "undefined" || !bridge.wifiNetworks) return []
        var out = []
        for (var i = 0; i < bridge.wifiNetworks.length; ++i) {
            var n = bridge.wifiNetworks[i]
            if (n.connected === true) continue
            out.push(n)
        }
        return out
    }

    onPasswordTargetSsidChanged: syncInputActive()
    onJoinOtherOpenChanged: {
        if (!joinOtherOpen) {
            clearHiddenCredentials()
        }
        syncInputActive()
    }
    onWifiOnChanged: {
        if (!wifiOn) {
            clearAllCredentials()
        }
    }

    function syncInputActive() {
        if (typeof bridge !== "undefined" && typeof bridge.setWifiInputActive === "function") {
            bridge.setWifiInputActive(passwordTargetSsid.length > 0 || joinOtherOpen)
        }
    }

    function iconForBars(b) {
        if (b >= 4) return "network-wireless-signal-excellent-symbolic"
        if (b === 3) return "network-wireless-signal-good-symbolic"
        if (b === 2) return "network-wireless-signal-ok-symbolic"
        return "network-wireless-signal-weak-symbolic"
    }

    readonly property int nearbyListHeight: {
        if (!wifiOn) return 68
        var cnt = nearbyNetworks.length
        if (cnt === 0) return wifiConn ? 42 : 76
        var baseH = Math.min(210, cnt * 42)
        return passwordTargetSsid.length > 0 ? Math.min(268, baseH + 54) : baseH
    }

    readonly property int cardHeight: Math.round(mainCol.implicitHeight + Theme.jelly.pad * 2)

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    Component.onDestruction: {
        if (typeof bridge !== "undefined" && bridge && typeof bridge.setWifiInputActive === "function") {
            bridge.setWifiInputActive(false)
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onWifiFlyoutOpenChanged() {
            if (!bridge.wifiFlyoutOpen) {
                root.joinOtherOpen = false
                root.clearAllCredentials()
            }
        }
    }

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        transform: Translate {
            y: wifiGlass.openOffsetY
        }

        JellyFluid {
            id: wifiGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: typeof bridge !== "undefined" && bridge && bridge.wifiFlyoutOpen
            openEdge: "top"
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "WifiQuickFlyout"
        }

        ColumnLayout {
            id: mainCol
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: Theme.jelly.pad
            spacing: Theme.jelly.spaceSm

            // ── Header: Title + Scan Spinner + Power Switch ──────────
            RowLayout {
                Layout.fillWidth: true
                Layout.minimumHeight: Theme.jelly.headerHeight
                Layout.leftMargin: Theme.jelly.headerInsetX
                Layout.rightMargin: Theme.jelly.headerInsetX
                Layout.topMargin: 2
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: "Wi-Fi"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: Theme.jelly.headerTitlePx
                        font.bold: true
                    }

                    Text {
                        text: typeof bridge !== "undefined"
                              ? (bridge.wifiConnecting && bridge.connectingSsid.length > 0
                                 ? ("Joining " + bridge.connectingSsid + "...")
                                 : (bridge.wifiScanning ? "Scanning nearby networks..." : bridge.wifiStatusMessage))
                              : "Not connected"
                        textFormat: Text.PlainText
                        color: root.pal.glassTextSecondary
                        font.family: "Inter"
                        font.pixelSize: Theme.jelly.headerSubtitlePx
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                // Refresh / Rescan button with smooth spin while scanning
                Rectangle {
                    width: 26
                    height: 26
                    radius: 13
                    visible: root.wifiOn
                    color: rescanMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    Image {
                        id: scanIcon
                        anchors.centerIn: parent
                        width: 14
                        height: 14
                        sourceSize.width: 28
                        sourceSize.height: 28
                        fillMode: Image.PreserveAspectFit
                        opacity: (typeof bridge !== "undefined" && bridge.wifiScanning) ? 0.95 : 0.78
                        source: "image://icon/view-refresh-symbolic?color=" + encodeURIComponent(root.pal.textPrimary)

                        RotationAnimation on rotation {
                            from: 0
                            to: 360
                            duration: 900
                            loops: Animation.Infinite
                            running: typeof bridge !== "undefined" && bridge.wifiScanning
                            onRunningChanged: {
                                if (!running) scanIcon.rotation = 0
                            }
                        }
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
                    readonly property bool checked: root.wifiOn
                    width: 40
                    height: 22
                    radius: 11
                    color: checked ? root.acc.primary : (root.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.16))
                    Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 9
                        y: 2
                        x: wifiSwitch.checked ? (parent.width - width - 2) : 2
                        color: wifiSwitch.checked ? root.acc.btn_text : "#FFFFFF"
                        Behavior on x {
                            SpringAnimation { spring: 6.0; damping: 0.72; epsilon: 0.25 }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                root.joinOtherOpen = false
                                root.clearAllCredentials()
                                bridge.setWifiEnabled(!bridge.wifiEnabled)
                            }
                        }
                    }
                }
            }

            // ── Active Wired / USB Tethering Pill ────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 32
                radius: 10
                visible: root.ethConnected
                color: root.isDark ? Qt.rgba(52 / 255.0, 211 / 255.0, 153 / 255.0, 0.13) : Qt.rgba(21 / 255.0, 128 / 255.0, 61 / 255.0, 0.10)

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        sourceSize.width: 28
                        sourceSize.height: 28
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/network-wired-symbolic?color=" + encodeURIComponent(root.pal.success)
                    }

                    Text {
                        text: (typeof bridge !== "undefined" && bridge.ethernetSummary.length > 0)
                              ? bridge.ethernetSummary : "Wired / USB Tethering Active"
                        textFormat: Text.PlainText
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            // ── Connected Network Hero Card ──────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 60
                radius: Theme.jelly.radiusRow
                visible: root.wifiOn && root.wifiConn
                color: {
                    const c = Qt.color(root.acc.primary)
                    return Qt.rgba(c.r, c.g, c.b, root.isDark ? 0.14 : 0.10)
                }
                border.width: 1
                border.color: {
                    const c = Qt.color(root.acc.primary)
                    return Qt.rgba(c.r, c.g, c.b, 0.35)
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10

                    Rectangle {
                        width: 34
                        height: 34
                        radius: 10
                        color: root.acc.primary

                        Image {
                            anchors.centerIn: parent
                            width: 17
                            height: 17
                            sourceSize.width: 34
                            sourceSize.height: 34
                            fillMode: Image.PreserveAspectFit
                            source: "image://icon/" + root.iconForBars(typeof bridge !== "undefined" ? bridge.networkBars : 4) + "?color=" + encodeURIComponent(root.acc.btn_text)
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            text: typeof bridge !== "undefined" ? bridge.connectedSsid : ""
                            textFormat: Text.PlainText
                            color: root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            readonly property string band: (typeof bridge !== "undefined" && bridge.wifiBand.length > 0) ? bridge.wifiBand : ""
                            readonly property string ip: (typeof bridge !== "undefined" && bridge.wifiIpAddress.length > 0) ? bridge.wifiIpAddress : ""
                            readonly property string sig: (typeof bridge !== "undefined" && bridge.wifiSignalPercent > 0) ? (bridge.wifiSignalPercent + "%") : ""
                            text: {
                                var parts = []
                                if (band.length > 0) parts.push(band)
                                if (sig.length > 0) parts.push(sig)
                                if (ip.length > 0) parts.push(ip)
                                return parts.length > 0 ? parts.join(" • ") : "Connected"
                            }
                            color: root.pal.glassTextSecondary
                            font.family: "Inter"
                            font.pixelSize: 10
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    // Disconnect + Forget Compact Pills (stable fixed widths, no hover jump)
                    Row {
                        spacing: 4

                        Rectangle {
                            width: 66
                            height: 24
                            radius: 7
                            color: disBtnMouse.containsMouse
                                   ? (root.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.10))
                                   : (root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                            Text {
                                anchors.centerIn: parent
                                text: "Disconnect"
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: disBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined") bridge.disconnectWifi()
                                }
                            }
                        }

                        Rectangle {
                            width: 24
                            height: 24
                            radius: 7
                            color: forgetMouse.containsMouse
                                   ? (root.isDark ? Qt.rgba(248/255.0, 113/255.0, 113/255.0, 0.22) : Qt.rgba(220/255.0, 38/255.0, 38/255.0, 0.14))
                                   : (root.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06))

                            Image {
                                anchors.centerIn: parent
                                width: 12
                                height: 12
                                sourceSize.width: 24
                                sourceSize.height: 24
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/user-trash-symbolic?color=" + encodeURIComponent(forgetMouse.containsMouse ? root.pal.error : root.pal.glassTextSecondary)
                            }

                            MouseArea {
                                id: forgetMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && bridge.connectedSsid.length > 0) {
                                        bridge.forgetWifi(bridge.connectedSsid)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Inline Connection Error Banner ───────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 28
                radius: 8
                visible: typeof bridge !== "undefined" && bridge.wifiErrorMessage && bridge.wifiErrorMessage.length > 0
                color: root.isDark ? Qt.rgba(248 / 255.0, 113 / 255.0, 113 / 255.0, 0.16) : Qt.rgba(220 / 255.0, 38 / 255.0, 38 / 255.0, 0.10)

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: Text.AlignVCenter
                    text: typeof bridge !== "undefined" ? bridge.wifiErrorMessage : ""
                    textFormat: Text.PlainText
                    color: root.pal.error
                    font.family: "Inter"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }

            // ── Nearby Networks Label ────────────────────────────────
            Text {
                visible: root.wifiOn
                text: "NEARBY NETWORKS"
                color: root.pal.glassTextSecondary
                font.family: "Inter"
                font.pixelSize: 10
                font.weight: Font.DemiBold
                font.letterSpacing: 0.7
                Layout.leftMargin: Theme.jelly.headerInsetX
            }

            // ── Wi-Fi Off / Empty Nearby Placeholder ─────────────────
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.nearbyListHeight
                visible: !root.wifiOn || root.nearbyNetworks.length === 0

                Text {
                    anchors.centerIn: parent
                    text: !root.wifiOn
                          ? "Turn on Wi-Fi to view available networks"
                          : ((typeof bridge !== "undefined" && bridge.wifiScanning)
                             ? "Searching for networks..."
                             : (root.wifiConn ? "No other networks in range" : "No networks found"))
                    color: root.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
            }

            // ── Clean Borderless Nearby Networks List ────────────────
            ListView {
                id: apListView
                Layout.fillWidth: true
                Layout.preferredHeight: root.nearbyListHeight
                clip: true
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                visible: root.wifiOn && root.nearbyNetworks.length > 0
                model: root.nearbyNetworks

                delegate: Column {
                    id: apDelegate
                    width: apListView.width
                    spacing: 4

                    readonly property bool isPrompting: root.passwordTargetSsid === modelData.ssid
                    readonly property string sigIcon: root.iconForBars(modelData.bars || 1)

                    onIsPromptingChanged: {
                        if (!isPrompting) {
                            passwordInput.text = ""
                        }
                    }

                    Connections {
                        target: root
                        function onNearbyCredentialsCleared() {
                            passwordInput.text = ""
                        }
                    }

                    Rectangle {
                        width: parent.width
                        height: 40
                        radius: 9
                        color: isPrompting
                               ? (root.isDark ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.06))
                               : (apMouse.containsMouse ? root.pal.hoverFill : "transparent")
                        Behavior on color { ColorAnimation { duration: 100 } }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 9

                            Rectangle {
                                width: 28
                                height: 28
                                radius: 8
                                color: root.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.045)

                                Image {
                                    anchors.centerIn: parent
                                    width: 15
                                    height: 15
                                    sourceSize.width: 30
                                    sourceSize.height: 30
                                    fillMode: Image.PreserveAspectFit
                                    source: "image://icon/" + sigIcon + "?color=" + encodeURIComponent(root.pal.textPrimary)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                Text {
                                    text: modelData.ssid || ""
                                    textFormat: Text.PlainText
                                    color: root.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    readonly property string secStr: modelData.security || "Open"
                                    readonly property string bandStr: (modelData.band && modelData.band.length > 0) ? (" • " + modelData.band) : ""
                                    text: secStr + bandStr
                                    textFormat: Text.PlainText
                                    color: root.pal.glassTextSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Image {
                                Layout.preferredWidth: 12
                                Layout.preferredHeight: 12
                                sourceSize.width: 24
                                sourceSize.height: 24
                                visible: modelData.secured === true
                                opacity: 0.65
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/changes-prevent-symbolic?color=" + encodeURIComponent(root.pal.glassTextSecondary)
                            }
                        }

                        MouseArea {
                            id: apMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: !root.isConnecting
                            cursorShape: root.isConnecting ? Qt.BusyCursor : Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge === "undefined" || root.isConnecting) return
                                root.joinOtherOpen = false
                                root.clearHiddenCredentials()
                                if (modelData.secured === true) {
                                    if (root.passwordTargetSsid === modelData.ssid) {
                                        root.clearNearbyCredentials()
                                        passwordInput.text = ""
                                    } else {
                                        root.passwordText = ""
                                        passwordInput.text = ""
                                        root.showPassword = false
                                        root.passwordTargetSsid = modelData.ssid
                                        const targetIdx = index
                                        Qt.callLater(function() {
                                            if (apDelegate && apDelegate.isPrompting && root.visible) {
                                                apListView.positionViewAtIndex(targetIdx, ListView.Contain)
                                                passwordInput.forceActiveFocus()
                                            }
                                        })
                                    }
                                } else {
                                    root.clearNearbyCredentials()
                                    passwordInput.text = ""
                                    bridge.connectWifi(modelData.ssid, "")
                                }
                            }
                        }
                    }

                    // Inline Password Entry Box
                    Rectangle {
                        width: parent.width
                        height: 44
                        radius: 9
                        visible: isPrompting
                        color: root.pal.glassRowBg
                        border.color: passwordInput.activeFocus ? root.acc.focus_ring : root.pal.glassRowBorder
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
                                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase |
                                                  (root.showPassword ? Qt.ImhNone : Qt.ImhHiddenText)
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                clip: true
                                selectByMouse: true
                                focus: isPrompting
                                onTextChanged: {
                                    if (apDelegate.isPrompting) root.passwordText = text
                                }
                                Keys.onReturnPressed: {
                                    if (text.length >= 8 && !root.isConnecting && typeof bridge !== "undefined") {
                                        var pw = text
                                        var targetSsid = modelData.ssid
                                        text = ""
                                        root.clearNearbyCredentials()
                                        bridge.connectWifi(targetSsid, pw)
                                    }
                                }
                                Keys.onEscapePressed: {
                                    text = ""
                                    root.clearNearbyCredentials()
                                }

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: "Enter Wi-Fi password..."
                                    color: root.pal.glassTextSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    visible: !passwordInput.text
                                }
                            }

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
                                    source: "image://icon/" + (root.showPassword ? "view-conceal-symbolic" : "view-reveal-symbolic") + "?color=" + encodeURIComponent(root.pal.textPrimary)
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
                                readonly property bool canJoin: passwordInput.text.length >= 8 && !root.isConnecting
                                Layout.preferredWidth: 60
                                Layout.preferredHeight: 28
                                radius: 7
                                color: root.acc.primary
                                opacity: canJoin ? 1.0 : 0.42

                                Text {
                                    anchors.centerIn: parent
                                    text: "Join"
                                    color: root.acc.btn_text
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: parent.canJoin
                                    cursorShape: parent.canJoin ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined" && parent.canJoin) {
                                            var pw = passwordInput.text
                                            var targetSsid = modelData.ssid
                                            passwordInput.text = ""
                                            root.clearNearbyCredentials()
                                            bridge.connectWifi(targetSsid, pw)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Expandable Join Hidden / Other Network Drawer ────────
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.wifiOn
                spacing: 6

                Rectangle {
                    Layout.fillWidth: true
                    height: 30
                    radius: 8
                    color: otherNetMouse.containsMouse ? root.pal.hoverFill : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8

                        Text {
                            text: "Other Network..."
                            color: root.pal.glassTextSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            Layout.fillWidth: true
                        }

                        Text {
                            text: root.joinOtherOpen ? "⌄" : "›"
                            color: root.pal.glassTextSecondary
                            font.pixelSize: 13
                        }
                    }

                    MouseArea {
                        id: otherNetMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.clearNearbyCredentials()
                            root.joinOtherOpen = !root.joinOtherOpen
                            if (root.joinOtherOpen) {
                                Qt.callLater(function() {
                                    if (root.joinOtherOpen && root.visible && hiddenSsidInput) {
                                        hiddenSsidInput.forceActiveFocus()
                                    }
                                })
                            } else {
                                root.clearHiddenCredentials()
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 78
                    radius: 10
                    visible: root.joinOtherOpen
                    color: root.pal.glassRowBg
                    border.color: root.pal.glassRowBorder
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6

                        TextInput {
                            id: hiddenSsidInput
                            Layout.fillWidth: true
                            height: 26
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            clip: true
                            onTextChanged: root.hiddenSsidText = text

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Network name (SSID)"
                                color: root.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                visible: !hiddenSsidInput.text
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            TextInput {
                                id: hiddenPassInput
                                Layout.fillWidth: true
                                height: 26
                                verticalAlignment: TextInput.AlignVCenter
                                echoMode: TextInput.Password
                                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase | Qt.ImhHiddenText
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                clip: true
                                onTextChanged: root.hiddenPassText = text

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    text: "Password (optional for open)"
                                    color: root.pal.glassTextSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    visible: !hiddenPassInput.text
                                }
                            }

                            Rectangle {
                                readonly property bool canJoinHidden: root.hiddenSsidText.trim().length > 0 &&
                                    (root.hiddenPassText.length === 0 || root.hiddenPassText.length >= 8) &&
                                    !root.isConnecting
                                width: 54
                                height: 24
                                radius: 6
                                color: root.acc.primary
                                opacity: canJoinHidden ? 1.0 : 0.42

                                Text {
                                    anchors.centerIn: parent
                                    text: "Join"
                                    color: root.acc.btn_text
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: parent.canJoinHidden
                                    cursorShape: parent.canJoinHidden ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        if (typeof bridge !== "undefined" && parent.canJoinHidden) {
                                            var s = root.hiddenSsidText.trim()
                                            var p = root.hiddenPassText
                                            root.joinOtherOpen = false
                                            root.clearHiddenCredentials()
                                            bridge.connectWifi(s, p)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: root.pal.borderSubtle }

            // ── Footer: Network Settings... ──────────────────────────
            Rectangle {
                Layout.fillWidth: true
                height: 30
                radius: Theme.jelly.radiusRow
                color: netSetMouse.containsMouse ? root.pal.hoverFill : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8

                    Image {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        sourceSize.width: 28
                        sourceSize.height: 28
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/preferences-system-network-symbolic?color=" + encodeURIComponent(root.acc.primary)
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
                        color: root.pal.glassTextSecondary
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
