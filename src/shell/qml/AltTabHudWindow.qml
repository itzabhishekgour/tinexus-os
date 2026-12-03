// ============================================================================
// AltTabHudWindow.qml — Frosted-Glass Alt+Tab App/Window Switcher HUD
// ============================================================================
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: hudWindow

    readonly property int shadowPad: 22
    readonly property int tileW: 84
    readonly property int tileH: 88
    readonly property int tileSpacing: 10
    readonly property int itemCount: (typeof bridge !== "undefined" && bridge && bridge.alttabEntries) ? Math.min(8, bridge.alttabEntries.length) : 0
    readonly property int cardWidth: Math.max(260, itemCount * tileW + Math.max(0, itemCount - 1) * tileSpacing + 32)
    readonly property int cardHeight: 146
    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)

    width: Screen.width > 0 ? Screen.width : 1920
    height: Screen.height > 0 ? Screen.height : 1080
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    readonly property bool hudOpen: typeof bridge !== "undefined" && bridge && bridge.alttabVisible && itemCount > 0
    property real fadeOpacity: 0.0
    property real animScale: 0.94

    visible: fadeOpacity > 0.01 || hudOpen

    function syncBackdropBlur() {
        if (typeof bridge !== "undefined" && bridge && typeof bridge.syncAltTabBlur === "function") {
            const en = hudWindow.visible && (hudWindow.hudOpen || hudWindow.fadeOpacity > 0.01);
            const bx = Math.max(0, Math.round((hudWindow.width - hudWindow.cardWidth) * 0.5));
            const by = Math.max(0, Math.round((hudWindow.height - hudWindow.cardHeight) * 0.5));
            bridge.syncAltTabBlur(en, bx, by, hudWindow.cardWidth, hudWindow.cardHeight);
        }
    }

    onVisibleChanged: syncBackdropBlur()
    onWidthChanged: syncBackdropBlur()
    onHeightChanged: syncBackdropBlur()

    onHudOpenChanged: {
        if (hudOpen) {
            closeAnim.stop();
            openAnim.restart();
        } else if (fadeOpacity > 0.01) {
            openAnim.stop();
            closeAnim.restart();
        }
        syncBackdropBlur();
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: hudWindow
            property: "fadeOpacity"
            to: 1.0
            duration: 150
            easing.type: Easing.OutCubic
        }
        SpringAnimation {
            target: hudWindow
            property: "animScale"
            to: 1.0
            spring: 6.2
            damping: 0.88
            epsilon: 0.001
        }
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation {
            target: hudWindow
            property: "fadeOpacity"
            to: 0.0
            duration: 110
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: hudWindow
            property: "animScale"
            to: 0.94
            duration: 110
            easing.type: Easing.InCubic
        }
    }

    // Full-screen subtle scrim behind the centered glass switcher
    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, (hudWindow.isDark ? 0.28 : 0.16) * hudWindow.fadeOpacity)
    }

    Item {
        id: hudCard
        objectName: "altTabHudCard"
        anchors.centerIn: parent
        width: hudWindow.cardWidth
        height: hudWindow.cardHeight
        opacity: hudWindow.fadeOpacity
        scale: hudWindow.animScale
        transformOrigin: Item.Center

        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 20
            blurAmount: 32
            fluidOpacity: hudWindow.isDark ? 0.82 : 0.86
            shadowEnabled: true
            topSpecularOpacity: hudWindow.isDark ? 0.16 : 0.45
        }

        Column {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            Item {
                id: tilesArea
                width: Math.max(1, hudWindow.itemCount * hudWindow.tileW + Math.max(0, hudWindow.itemCount - 1) * hudWindow.tileSpacing)
                height: hudWindow.tileH
                anchors.horizontalCenter: parent.horizontalCenter

                // Smoothly gliding spring selection highlight pill
                Rectangle {
                    id: selHighlight
                    readonly property int safeIdx: (typeof bridge !== "undefined" && bridge)
                        ? Math.max(0, Math.min(hudWindow.itemCount - 1, bridge.alttabIndex))
                        : 0
                    x: safeIdx * (hudWindow.tileW + hudWindow.tileSpacing)
                    y: 0
                    width: hudWindow.tileW
                    height: hudWindow.tileH
                    radius: 14
                    visible: hudWindow.itemCount > 0
                    color: hudWindow.acc.selected_tint
                    border.color: hudWindow.acc.primary
                    border.width: 1.5

                    Behavior on x {
                        SpringAnimation {
                            spring: 6.4
                            damping: 0.88
                            epsilon: 0.25
                        }
                    }
                }

                Row {
                    anchors.fill: parent
                    spacing: hudWindow.tileSpacing

                    Repeater {
                        model: (typeof bridge !== "undefined" && bridge) ? bridge.alttabEntries : []

                        delegate: Item {
                            id: tileDelegate
                            width: hudWindow.tileW
                            height: hudWindow.tileH
                            readonly property bool isSelected: (typeof bridge !== "undefined" && bridge) && bridge.alttabIndex === index
                            readonly property real tileScale: isSelected ? 1.06 : 0.96

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: {
                                    if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                        bridge.selectAltTabIndex(index, false);
                                    }
                                }
                                onClicked: {
                                    if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                        bridge.selectAltTabIndex(index, true);
                                    }
                                }
                            }

                            Image {
                                id: tileIcon
                                anchors.centerIn: parent
                                width: 52
                                height: 52
                                sourceSize.width: 104
                                sourceSize.height: 104
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                scale: tileDelegate.tileScale
                                Behavior on scale {
                                    SpringAnimation { spring: 6.2; damping: 0.86; epsilon: 0.002 }
                                }
                                source: (modelData.iconUrl && modelData.iconUrl.length > 0) ? modelData.iconUrl : ""
                                visible: source.toString().length > 0 && status === Image.Ready
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 52
                                height: 52
                                radius: 13
                                visible: !tileIcon.visible
                                scale: tileDelegate.tileScale
                                Behavior on scale {
                                    SpringAnimation { spring: 6.2; damping: 0.86; epsilon: 0.002 }
                                }
                                color: tileDelegate.isSelected ? hudWindow.acc.selected_tint : hudWindow.pal.hoverFill
                                border.color: hudWindow.pal.borderHairline
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: {
                                        var label = (modelData.title && modelData.title.length > 0) ? modelData.title : (modelData.appId || "A");
                                        return label.substring(0, 1).toUpperCase();
                                    }
                                    color: hudWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 22
                                    font.weight: Font.Bold
                                }
                            }
                        }
                    }
                }
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                maximumLineCount: 1
                color: hudWindow.pal.textPrimary
                font.family: "Inter"
                font.pixelSize: 13
                font.weight: Font.DemiBold
                text: {
                    if (typeof bridge === "undefined" || !bridge || !bridge.alttabEntries || bridge.alttabEntries.length === 0) return "";
                    var idx = Math.max(0, Math.min(bridge.alttabEntries.length - 1, bridge.alttabIndex));
                    return bridge.alttabEntries[idx].title || bridge.alttabEntries[idx].appId || "";
                }
            }
        }
    }
}
