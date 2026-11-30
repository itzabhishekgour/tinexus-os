// ============================================================================
// TopBar.qml — 32px Top Navigation Bar with LiquidGlass Toolbar Material
// Refactored: Pure SVG icon pipeline via TinexusIconProvider (Zero Canvas 2D)
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    width: parent ? parent.width : (Screen.width > 0 ? Screen.width : 1920)
    height: 32
    readonly property bool notchExpanded: centerNotch.expanded
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    // Canonical trigger item references for precise dynamic flyout alignment
    readonly property Item logoTriggerItem: logoBtn
    readonly property Item appTriggerItem: appTrigger
    readonly property Item briTriggerItem: briTrigger
    readonly property Item volTriggerItem: volTrigger
    readonly property Item batTriggerItem: batTrigger
    readonly property Item wifiTriggerItem: wifiTrigger
    readonly property Item notifTriggerItem: notifTrigger
    readonly property Item centerNotchItem: centerNotch

    LiquidGlass {
        id: barBg
        anchors.fill: parent
        materialType: "toolbar"
        cornerRadius: 0
        fluidOpacity: root.isDark ? 0.62 : 0.84
        shadowEnabled: false
    }

    // ── Left: Logo + Applications Dropdown ──────────────────────
    Row {
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        // Tinexus Official Logo Button
        Rectangle {
            id: logoBtn
            width: 28
            height: 24
            radius: 5
            color: logoMouse.containsMouse ? root.pal.hoverFill : "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            Image {
                id: logoImg
                anchors.centerIn: parent
                width: 18
                height: 18
                source: (typeof bridge !== "undefined" && bridge.logoUrl.length > 0)
                        ? bridge.logoUrl
                        : "image://icon/tinexus-logo"
                fillMode: Image.PreserveAspectFit
            }

            MouseArea {
                id: logoMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        bridge.toggleLogoMenu();
                    }
                }
            }
        }

        // Clickable "Applications" Dropdown Trigger
        Rectangle {
            id: appTrigger
            height: 24
            width: appRow.implicitWidth + 14
            radius: 5
            color: (appMouse.containsMouse || (typeof bridge !== "undefined" && bridge.appMenuOpen))
                   ? root.pal.hoverFill : "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            Row {
                id: appRow
                anchors.centerIn: parent
                spacing: 6

                Image {
                    width: 14
                    height: 14
                    source: "image://icon/view-app-grid-symbolic?color=" +
                            (appMouse.containsMouse || (typeof bridge !== "undefined" && bridge.appMenuOpen) ? root.acc.primary : root.pal.textPrimary)
                    fillMode: Image.PreserveAspectFit
                    anchors.verticalCenter: parent.verticalCenter
                }

                Text {
                    text: "Applications"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    anchors.verticalCenter: parent.verticalCenter
                }

                Image {
                    width: 9
                    height: 9
                    source: "image://icon/pan-down-symbolic?color=" +
                            (appMouse.containsMouse || (typeof bridge !== "undefined" && bridge.appMenuOpen) ? root.pal.textPrimary : root.pal.textSecondary)
                    fillMode: Image.PreserveAspectFit
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            MouseArea {
                id: appMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        bridge.toggleAppMenu();
                    }
                }
            }
        }

        // Subtle Tinexus Space Pill Indicator (shown when >1 Space active or on Space 2+)
        Rectangle {
            id: spacePill
            visible: typeof bridge !== "undefined" && (bridge.activeSpacesCount > 1 || bridge.activeSpaceFullscreen || bridge.activeWorkspaceId > 1)
            height: 20
            width: spaceLabel.implicitWidth + 16
            radius: 10
            color: spaceMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
            border.color: root.pal.borderSubtle
            border.width: 1
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

            Text {
                id: spaceLabel
                anchors.centerIn: parent
                text: (typeof bridge !== "undefined") ? bridge.activeSpaceLabel : "Desktop 1"
                color: root.pal.textPrimary
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.Medium
                elide: Text.ElideRight
                maximumLineCount: 1
                width: Math.min(implicitWidth, 120)
                horizontalAlignment: Text.AlignHCenter
            }

            MouseArea {
                id: spaceMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        var targetWs = (bridge.activeWorkspaceId === 1) ? 2 : 1;
                        bridge.switchWorkspace(targetWs);
                    }
                }
            }
        }
    }

    // ── Center: Reactive Dynamic Island Aura Notch ───────────────
    AuraNotch {
        id: centerNotch
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 1
    }

    // ── Right: Control Center & Status Tray ─────────────────────
    Row {
        id: rightTray
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        // Brightness trigger
        Rectangle {
            id: briTrigger
            width: 28
            height: 24
            radius: 5
            color: briMouse.containsMouse || (typeof bridge !== "undefined" && bridge.brightnessFlyoutOpen)
                   ? root.pal.hoverFill : "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            Image {
                anchors.centerIn: parent
                width: 16
                height: 16
                source: "image://icon/display-brightness-symbolic?color=" +
                        (briMouse.containsMouse ? root.acc.primary : root.pal.textPrimary)
                fillMode: Image.PreserveAspectFit
            }

            MouseArea {
                id: briMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: { if (typeof bridge !== "undefined") bridge.toggleBrightness(); }
            }
        }

        // Volume trigger
        Rectangle {
            id: volTrigger
            width: 28
            height: 24
            radius: 5
            color: volMouse.containsMouse || (typeof bridge !== "undefined" && bridge.volumeFlyoutOpen)
                   ? root.pal.hoverFill : "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            readonly property bool isMuted: typeof bridge !== "undefined" && (bridge.soundMuted || bridge.volume === 0)
            readonly property int volLevel: typeof bridge !== "undefined" ? bridge.volume : 50
            readonly property string volIcon: {
                if (isMuted) return "audio-volume-muted-symbolic";
                if (volLevel < 33) return "audio-volume-low-symbolic";
                if (volLevel < 67) return "audio-volume-medium-symbolic";
                return "audio-volume-high-symbolic";
            }

            Image {
                anchors.centerIn: parent
                width: 16
                height: 16
                source: "image://icon/" + volTrigger.volIcon + "?color=" +
                        (volMouse.containsMouse ? root.acc.primary : (volTrigger.isMuted ? root.pal.error : root.pal.textPrimary))
                fillMode: Image.PreserveAspectFit
            }

            MouseArea {
                id: volMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: { if (typeof bridge !== "undefined") bridge.toggleVolume(); }
            }
        }

        // Battery status
        Rectangle {
            id: batTrigger
            height: 24
            width: batRow.implicitWidth + 8
            radius: 5
            color: "transparent"
            anchors.verticalCenter: parent.verticalCenter

            readonly property int pct: typeof bridge !== "undefined" ? bridge.batteryPercent : -1
            readonly property bool charging: typeof bridge !== "undefined" ? bridge.batteryCharging : false
            readonly property int pctMode: typeof bridge !== "undefined" ? bridge.batteryPctMode : 2
            readonly property bool isCritical: pct >= 0 && pct <= 20 && !charging

            Row {
                id: batRow
                anchors.centerIn: parent
                spacing: 5

                // Mode 2: Outside Battery percentage label
                Text {
                    visible: batTrigger.pctMode === 2
                    text: batTrigger.pct >= 0 ? (batTrigger.pct + "%") : "AC"
                    color: batTrigger.isCritical ? root.pal.error : root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    font.features: ({ "tnum": 1 })
                    anchors.verticalCenter: parent.verticalCenter
                }

                // Sleek Tinexus battery capsule with optional embedded percentage & charging fill
                Row {
                    spacing: 1
                    anchors.verticalCenter: parent.verticalCenter

                    Rectangle {
                        id: batBody
                        width: (batTrigger.pctMode === 1 && batTrigger.pct >= 0) ? 28 : 22
                        height: 13
                        radius: 3.5
                        color: root.pal.hoverFill
                        border.width: 1
                        border.color: batTrigger.charging
                                      ? root.pal.success
                                      : (batTrigger.isCritical ? root.pal.error : root.pal.textSecondary)

                        // Dynamic charge fill
                        Rectangle {
                            id: batFill
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.margins: 2
                            radius: 1.8
                            readonly property real frac: batTrigger.pct >= 0 ? Math.max(0.08, Math.min(1.0, batTrigger.pct / 100.0)) : 1.0
                            width: Math.max(2, (parent.width - 4) * frac)
                            color: batTrigger.charging
                                   ? root.pal.success
                                   : (batTrigger.isCritical ? root.pal.error : root.pal.textPrimary)
                        }

                        // Mode 1: Percentage centered inside battery capsule
                        Text {
                            anchors.centerIn: parent
                            visible: batTrigger.pctMode === 1 && batTrigger.pct >= 0
                            text: String(batTrigger.pct)
                            color: (batFill.width > batBody.width * 0.45) ? root.pal.bgCanvas : root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 9
                            font.weight: Font.Bold
                            font.features: ({ "tnum": 1 })
                        }
                    }

                    // Positive terminal nub
                    Rectangle {
                        width: 2
                        height: 5
                        radius: 1
                        color: batBody.border.color
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                // Crisp Realtime Lightning Charging Bolt
                Canvas {
                    visible: batTrigger.charging || batTrigger.pct < 0
                    width: 9
                    height: 13
                    anchors.verticalCenter: parent.verticalCenter
                    property string boltColor: root.pal.success
                    onBoltColorChanged: if (visible) requestPaint()
                    onVisibleChanged: if (visible) requestPaint()
                    Component.onCompleted: if (visible) requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.fillStyle = boltColor
                        ctx.beginPath()
                        ctx.moveTo(5.6, 0.5)
                        ctx.lineTo(1.0, 7.2)
                        ctx.lineTo(4.4, 7.2)
                        ctx.lineTo(3.3, 12.5)
                        ctx.lineTo(8.0, 5.5)
                        ctx.lineTo(4.6, 5.5)
                        ctx.closePath()
                        ctx.fill()
                    }
                }
            }
        }

        // Wi-Fi trigger
        Rectangle {
            id: wifiTrigger
            width: 28
            height: 24
            radius: 5
            color: wifiMouse.containsMouse || (typeof bridge !== "undefined" && bridge.wifiFlyoutOpen)
                   ? root.pal.hoverFill : "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            readonly property bool connected: typeof bridge !== "undefined" ? bridge.networkConnected : false
            readonly property bool wifiConnected: typeof bridge !== "undefined" ? bridge.wifiConnected : false
            readonly property bool ethConnected: typeof bridge !== "undefined" ? bridge.ethernetConnected : false
            readonly property string netType: typeof bridge !== "undefined" ? bridge.activeNetworkType : "none"
            readonly property int bars: typeof bridge !== "undefined" ? bridge.networkBars : 0
            readonly property string wifiIcon: {
                if (!connected) return "network-wireless-offline-symbolic";
                if (netType === "wired" || ethConnected) return "network-wired-symbolic";
                if (bars >= 4) return "network-wireless-signal-excellent-symbolic";
                if (bars === 3) return "network-wireless-signal-good-symbolic";
                if (bars === 2) return "network-wireless-signal-ok-symbolic";
                if (bars === 1) return "network-wireless-signal-weak-symbolic";
                return "network-wireless-signal-none-symbolic";
            }

            Image {
                anchors.centerIn: parent
                width: 16
                height: 16
                source: "image://icon/" + wifiTrigger.wifiIcon + "?color=" +
                        (wifiMouse.containsMouse ? root.acc.primary : (wifiTrigger.connected ? root.pal.textPrimary : root.pal.textDisabled))
                fillMode: Image.PreserveAspectFit
            }

            MouseArea {
                id: wifiMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        bridge.toggleWifiFlyout();
                    }
                }
            }
        }

        // Notification Bell
        Rectangle {
            id: notifTrigger
            width: 28
            height: 24
            radius: 5
            color: notifMouse.containsMouse || (typeof bridge !== "undefined" && bridge.notificationsOpen)
                   ? root.pal.hoverFill : "transparent"
            anchors.verticalCenter: parent.verticalCenter
            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

            Image {
                anchors.centerIn: parent
                width: 16
                height: 16
                source: "image://icon/preferences-system-notifications-symbolic?color=" +
                        (notifMouse.containsMouse ? root.acc.primary : root.pal.textPrimary)
                fillMode: Image.PreserveAspectFit
            }

            // Unread notification badge dot
            Rectangle {
                anchors.top: parent.top
                anchors.topMargin: 3
                anchors.right: parent.right
                anchors.rightMargin: 4
                width: 6
                height: 6
                radius: 3
                color: root.pal.warning
                visible: typeof bridge !== "undefined" && bridge.notifications && bridge.notifications.length > 0
            }

            MouseArea {
                id: notifMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: { if (typeof bridge !== "undefined") bridge.toggleNotifications(); }
            }
        }
    }
}
