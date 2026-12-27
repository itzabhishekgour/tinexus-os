// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AuraHubFlyout.qml — Floating Tile Controls Panel (no outer glass container)
// 4 toggle tiles (2x2, identical y/height per row) + 1 slider card.
// Width: 288px, gap: 8px (unblurred via perTileBlur SHELL_BLUR_REGION, untinted;
// outer rect stays in input mask with absorbsCardInput: false so gap clicks hit
// the backdrop MouseArea and close the hub while tile shadows remain intact).
// Compositor corner radius for tinexus-shell is 28px (clamped to h/2 in shader).
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 288
    readonly property int tileGap: Theme.jelly.spaceSm // 8
    readonly property int tileW: (cardWidth - tileGap) / 2 // 140
    readonly property int tileH: 52
    readonly property int tileRadius: Math.min(Theme.jelly.radiusPopup, Math.round(tileH * 0.5)) // 26 (matches compositor clamp)
    readonly property int sliderCardH: 76
    readonly property int sliderCardRadius: Theme.jelly.radiusPopup // 28
    readonly property bool perTileBlur: true
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property bool reducedMotion: Theme.motion.reducedMotion ||
                                          (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)

    // 2 rows of 52 + 8 gap + 8 gap + 76 slider card = 196px
    readonly property int cardHeight: tileH * 2 + tileGap * 2 + sliderCardH

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    // Helper: reusable floating toggle tile (only pressed tile squishes)
    component ControlTile: Item {
        id: tile
        property bool active: false
        property bool useWarning: false
        property string iconName: ""
        property string titleText: ""
        property string subtitleText: ""
        signal clicked()

        property bool jellyBlurTile: true
        width: root.tileW
        height: root.tileH

        transform: Scale {
            origin.x: tile.width * 0.5
            origin.y: tile.height * 0.5
            xScale: (!root.reducedMotion && tileMouse.pressed) ? 0.92 : 1.0
            yScale: (!root.reducedMotion && tileMouse.pressed) ? 0.86 : 1.0
            Behavior on xScale {
                NumberAnimation {
                    duration: root.reducedMotion ? 0 : (tileMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                    easing.type: tileMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                    easing.amplitude: 1.0
                    easing.period: 0.42
                }
            }
            Behavior on yScale {
                NumberAnimation {
                    duration: root.reducedMotion ? 0 : (tileMouse.pressed ? Theme.jelly.pressInMs : Theme.jelly.pressReleaseMs)
                    easing.type: tileMouse.pressed ? Easing.OutCubic : Easing.OutElastic
                    easing.amplitude: 1.0
                    easing.period: 0.42
                }
            }
        }

        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            usePanelOpacity: true
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: root.tileRadius
            reducedMotion: root.reducedMotion
            traceLabel: "AuraHubTile:" + tile.titleText
        }

        // Subtle active accent wash over the tile material
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(0, root.tileRadius - 1)
            visible: tile.active
            color: tile.useWarning
                ? Qt.rgba(Qt.color(root.pal.warning).r, Qt.color(root.pal.warning).g, Qt.color(root.pal.warning).b, root.isDark ? 0.20 : 0.16)
                : Qt.rgba(Qt.color(root.acc.primary).r, Qt.color(root.acc.primary).g, Qt.color(root.acc.primary).b, root.isDark ? 0.20 : 0.14)
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 14
            spacing: 8

            Rectangle {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                radius: 14
                color: tile.active
                    ? (tile.useWarning ? root.pal.warning : root.acc.primary)
                    : root.pal.glassRowBg
                border.color: tile.active ? "transparent" : root.pal.glassRowBorder
                border.width: 1

                Image {
                    anchors.centerIn: parent
                    width: 14
                    height: 14
                    fillMode: Image.PreserveAspectFit
                    source: "image://icon/" + tile.iconName + "?color=" + encodeURIComponent(
                        tile.active ? (tile.useWarning ? "#191816" : root.acc.btn_text) : root.pal.textPrimary)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Text {
                    text: tile.titleText
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Text {
                    text: tile.subtitleText
                    color: root.pal.glassTextSecondary
                    font.family: "Inter"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: tile.clicked()
        }
    }

    Item {
        id: cardsRoot
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        // Keep cardsRoot strictly fill-free; each tile owns its own JellyFluid material + shadow.

        // Row 1 (exact same y = 0, h = 52 -> clean unbanded blur rects)
        ControlTile {
            x: 0
            y: 0
            active: typeof bridge !== "undefined" && bridge.wifiEnabled
            iconName: active ? "network-wireless-signal-excellent-symbolic" : "network-wireless-offline-symbolic"
            titleText: "Wi-Fi"
            subtitleText: typeof bridge !== "undefined"
                ? (bridge.wifiConnected && bridge.connectedSsid.length > 0 ? bridge.connectedSsid : (bridge.wifiEnabled ? "On" : "Off"))
                : "On"
            onClicked: if (typeof bridge !== "undefined") bridge.setWifiEnabled(!bridge.wifiEnabled)
        }

        ControlTile {
            x: root.tileW + root.tileGap
            y: 0
            active: typeof bridge !== "undefined" && bridge.bluetoothEnabled
            iconName: "bluetooth-active-symbolic"
            titleText: "Bluetooth"
            subtitleText: typeof bridge !== "undefined"
                ? (bridge.bluetoothEnabled ? "On" : (bridge.bluetoothAvailable ? "Off" : "Unavailable"))
                : "Off"
            onClicked: {
                if (typeof bridge !== "undefined") {
                    if (bridge.bluetoothAvailable) bridge.toggleBluetooth()
                    else bridge.openBluetoothSettings()
                }
            }
        }

        // Row 2 (exact same y = 60, h = 52 -> clean unbanded blur rects)
        ControlTile {
            x: 0
            y: root.tileH + root.tileGap
            active: root.isDark
            iconName: "weather-clear-night-symbolic"
            titleText: root.isDark ? "Dark Mode" : "Light Mode"
            subtitleText: root.isDark ? "Dusk" : "Daylight"
            onClicked: if (typeof bridge !== "undefined") bridge.toggleDarkMode()
        }

        ControlTile {
            x: root.tileW + root.tileGap
            y: root.tileH + root.tileGap
            active: typeof bridge !== "undefined" && bridge.energySaverEnabled
            useWarning: true
            iconName: "power-profile-power-saver-symbolic"
            titleText: "Energy"
            subtitleText: active ? "Saver" : "Balanced"
            onClicked: if (typeof bridge !== "undefined") bridge.toggleEnergySaver()
        }

        // Sliders Card (y = 120, h = 76, r = 28)
        Item {
            id: slidersCard
            property bool jellyBlurTile: true
            x: 0
            y: (root.tileH + root.tileGap) * 2
            width: root.cardWidth
            height: root.sliderCardH

            JellyFluid {
                anchors.fill: parent
                materialType: "popover"
                jellyStyleV1: true
                usePanelOpacity: true
                elevation: 2
                darkMode: root.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
                cornerRadius: root.sliderCardRadius
                reducedMotion: root.reducedMotion
                traceLabel: "AuraHubSliders"
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.jelly.pad
                anchors.rightMargin: Theme.jelly.pad
                anchors.topMargin: 8
                anchors.bottomMargin: 8
                spacing: 4

                // Brightness Row
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.jelly.headerIconGap

                    Item {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24

                        Image {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            fillMode: Image.PreserveAspectFit
                            source: "image://icon/display-brightness-symbolic?color=" + encodeURIComponent(root.pal.warning)
                        }
                    }

                    TinexusSlider {
                        id: hubBriSlider
                        Layout.fillWidth: true
                        from: 5
                        to: 100
                        stepSize: 1
                        property bool _dragging: false
                        value: typeof bridge !== "undefined" ? bridge.brightness : 45
                        onPressedChanged: {
                            if (typeof bridge === "undefined") return
                            if (pressed && !_dragging) {
                                _dragging = true
                                bridge.beginBrightnessDrag()
                            } else if (!pressed && _dragging) {
                                _dragging = false
                                bridge.endBrightnessDrag()
                            }
                        }
                        onMoved: (val) => {
                            if (typeof bridge !== "undefined") bridge.brightness = Math.round(val)
                        }
                        onReleased: (val) => {
                            if (typeof bridge !== "undefined") {
                                bridge.brightness = Math.round(val)
                                if (_dragging) {
                                    _dragging = false
                                    bridge.endBrightnessDrag()
                                }
                            }
                        }
                        Component.onDestruction: {
                            if (_dragging && typeof bridge !== "undefined") {
                                _dragging = false
                                bridge.endBrightnessDrag()
                            }
                        }
                    }

                    Text {
                        Layout.preferredWidth: 38
                        horizontalAlignment: Text.AlignRight
                        text: Math.round(hubBriSlider._liveValue) + "%"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: Theme.jelly.sliderValuePx
                        font.weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                    }
                }

                // Volume Row
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.jelly.headerIconGap

                    Rectangle {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        radius: 12
                        color: volMuteMouse.containsMouse ? root.pal.hoverFill : "transparent"

                        Image {
                            anchors.centerIn: parent
                            width: 15
                            height: 15
                            fillMode: Image.PreserveAspectFit
                            source: "image://icon/" + ((typeof bridge !== "undefined" && (bridge.soundMuted || hubVolSlider._liveValue === 0))
                                ? "audio-volume-muted-symbolic?color=" + encodeURIComponent(root.pal.error)
                                : "audio-volume-high-symbolic?color=" + encodeURIComponent(root.acc.primary))
                        }

                        MouseArea {
                            id: volMuteMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.soundMuted = !bridge.soundMuted
                            }
                        }
                    }

                    TinexusSlider {
                        id: hubVolSlider
                        Layout.fillWidth: true
                        from: 0
                        to: 100
                        stepSize: 1
                        property bool _dragging: false
                        value: typeof bridge !== "undefined" ? bridge.volume : 75
                        onPressedChanged: {
                            if (typeof bridge === "undefined") return
                            if (pressed && !_dragging) {
                                _dragging = true
                                bridge.beginVolumeDrag()
                            } else if (!pressed && _dragging) {
                                _dragging = false
                                bridge.endVolumeDrag()
                            }
                        }
                        onMoved: (val) => {
                            if (typeof bridge !== "undefined") bridge.volume = Math.round(val)
                        }
                        onReleased: (val) => {
                            if (typeof bridge !== "undefined") {
                                bridge.volume = Math.round(val)
                                if (_dragging) {
                                    _dragging = false
                                    bridge.endVolumeDrag()
                                }
                            }
                        }
                        Component.onDestruction: {
                            if (_dragging && typeof bridge !== "undefined") {
                                _dragging = false
                                bridge.endVolumeDrag()
                            }
                        }
                    }

                    Text {
                        Layout.preferredWidth: 38
                        horizontalAlignment: Text.AlignRight
                        text: (typeof bridge !== "undefined" && bridge.soundMuted) ? "Mute" : (Math.round(hubVolSlider._liveValue) + "%")
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: Theme.jelly.sliderValuePx
                        font.weight: Font.DemiBold
                        font.features: ({ "tnum": 1 })
                    }
                }
            }
        }
    }
}
