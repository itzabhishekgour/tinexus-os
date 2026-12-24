// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AltTabHudWindow.qml — Floating Glass Window Card Alt+Tab Switcher HUD
// Zero fullscreen dim/blur scrim; supports Alt+Tab, Shift+Tab, Left/Right/Esc
// ============================================================================
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: hudWindow

    readonly property int itemCount: (typeof bridge !== "undefined" && bridge && bridge.alttabEntries) ? Math.min(8, bridge.alttabEntries.length) : 0
    readonly property int tileSpacing: 12
    readonly property int maxTileW: Math.max(112, Math.floor((Math.min(width, 1600) - 100 - Math.max(0, itemCount - 1) * tileSpacing) / Math.max(1, itemCount)))
    readonly property int tileW: Math.min(itemCount <= 5 ? 196 : 156, maxTileW)
    readonly property int tileH: 132
    readonly property int cardWidth: Math.max(360, itemCount * tileW + Math.max(0, itemCount - 1) * tileSpacing + 40)
    readonly property int cardHeight: 216
    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)

    width: Screen.width > 0 ? Screen.width : 1920
    height: Screen.height > 0 ? Screen.height : 1080
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    readonly property bool hudOpen: typeof bridge !== "undefined" && bridge && bridge.alttabVisible && itemCount > 0
    property real fadeOpacity: 0.0
    property real animScale: 0.95

    visible: fadeOpacity > 0.01 || hudOpen

    function syncBackdropBlur() {
        if (typeof bridge !== "undefined" && bridge && typeof bridge.syncAltTabBlur === "function") {
            const en = hudWindow.visible && (hudWindow.hudOpen || closeAnim.running);
            const bx = Math.max(0, Math.round((hudWindow.width - hudWindow.cardWidth) * 0.5));
            const by = Math.max(0, Math.round((hudWindow.height - hudWindow.cardHeight) * 0.5));
            bridge.syncAltTabBlur(en, bx, by, hudWindow.cardWidth, hudWindow.cardHeight);
        }
    }

    onVisibleChanged: {
        console.info("[AltTab-QML] visibleChanged visible=" + visible
                     + " hudOpen=" + hudOpen
                     + " fadeOpacity=" + fadeOpacity.toFixed(3)
                     + " itemCount=" + itemCount);
        syncBackdropBlur();
    }
    onWidthChanged: syncBackdropBlur()
    onHeightChanged: syncBackdropBlur()
    onCardWidthChanged: syncBackdropBlur()
    onCardHeightChanged: syncBackdropBlur()

    onHudOpenChanged: {
        console.info("[AltTab-QML] hudOpenChanged hudOpen=" + hudOpen
                     + " visible=" + visible
                     + " fadeOpacity=" + fadeOpacity.toFixed(3)
                     + " itemCount=" + itemCount);
        if (hudOpen) {
            closeAnim.stop();
            openAnim.restart();
        } else {
            openAnim.stop();
            if (fadeOpacity > 0.01) {
                closeAnim.restart();
            } else {
                closeAnim.stop();
                fadeOpacity = 0.0;
                animScale = 0.95;
            }
        }
        syncBackdropBlur();
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: hudWindow
            property: "fadeOpacity"
            to: 1.0
            duration: 140
            easing.type: Easing.OutCubic
        }
        SpringAnimation {
            target: hudWindow
            property: "animScale"
            to: 1.0
            spring: 6.4
            damping: 0.88
            epsilon: 0.001
        }
        onFinished: {
            if (!hudWindow.hudOpen) {
                hudWindow.fadeOpacity = 0.0;
                hudWindow.animScale = 0.95;
                hudWindow.syncBackdropBlur();
            }
        }
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation {
            target: hudWindow
            property: "fadeOpacity"
            to: 0.0
            duration: 95
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: hudWindow
            property: "animScale"
            to: 0.95
            duration: 95
            easing.type: Easing.InCubic
        }
        onFinished: {
            console.info("[AltTab-QML] closeAnim.onFinished hudOpen=" + hudWindow.hudOpen
                         + " fadeOpacity=" + hudWindow.fadeOpacity.toFixed(3)
                         + " visible=" + hudWindow.visible);
            if (!hudWindow.hudOpen) {
                hudWindow.fadeOpacity = 0.0;
                hudWindow.animScale = 0.95;
                hudWindow.syncBackdropBlur();
            }
        }
    }

    Item {
        id: hudCard
        objectName: "altTabHudCard"
        anchors.centerIn: parent
        width: hudWindow.cardWidth
        height: hudWindow.cardHeight
        opacity: hudWindow.fadeOpacity

        // Open motion lives strictly on the JellyFluid material layer; window titles & icons never scale/distort
        JellyFluid {
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: hudWindow.hudOpen
            openEdge: "center"
            elevation: 3
            darkMode: hudWindow.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            shadowEnabled: true
            traceLabel: "AltTabHudWindow"
        }

        Column {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            Item {
                id: tilesArea
                width: Math.max(1, hudWindow.itemCount * hudWindow.tileW + Math.max(0, hudWindow.itemCount - 1) * hudWindow.tileSpacing)
                height: hudWindow.tileH
                anchors.horizontalCenter: parent.horizontalCenter

                Row {
                    anchors.fill: parent
                    spacing: hudWindow.tileSpacing

                    Repeater {
                        model: (typeof bridge !== "undefined" && bridge) ? bridge.alttabEntries : []

                        delegate: Rectangle {
                            id: tileDelegate
                            required property var modelData
                            required property int index
                            readonly property bool isSelected: (typeof bridge !== "undefined" && bridge) && bridge.alttabIndex === index
                            readonly property string cardLabel: (modelData.title && modelData.title.length > 0)
                                                                ? modelData.title
                                                                : (modelData.appId || "Window")

                            width: hudWindow.tileW
                            height: hudWindow.tileH
                            radius: 14
                            scale: isSelected ? 1.04 : 0.98
                            color: isSelected
                                   ? hudWindow.acc.selected_tint
                                   : (tileMouse.containsMouse
                                      ? hudWindow.pal.hoverFill
                                      : (hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04)))
                            border.color: isSelected
                                          ? hudWindow.acc.primary
                                          : (tileMouse.containsMouse ? hudWindow.pal.textSecondary : hudWindow.pal.borderHairline)
                            border.width: isSelected ? 2 : 1

                            Behavior on scale {
                                SpringAnimation { spring: 6.4; damping: 0.86; epsilon: 0.002 }
                            }
                            Behavior on color {
                                ColorAnimation { duration: 100 }
                            }

                            MouseArea {
                                id: tileMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: {
                                    if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                        bridge.selectAltTabIndex(tileDelegate.index, false);
                                    }
                                }
                                onClicked: {
                                    if (typeof bridge !== "undefined" && bridge && hudWindow.hudOpen) {
                                        bridge.selectAltTabIndex(tileDelegate.index, true);
                                    }
                                }
                            }

                            // Mini window chrome header bar
                            Rectangle {
                                id: miniChrome
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.margins: 5
                                height: 18
                                radius: 7
                                color: tileDelegate.isSelected
                                       ? Qt.rgba(hudWindow.acc.primary.r, hudWindow.acc.primary.g, hudWindow.acc.primary.b, 0.22)
                                       : (hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05))

                                Row {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 4

                                    Rectangle { width: 5; height: 5; radius: 2.5; color: "#EF4444"; opacity: tileDelegate.isSelected ? 0.95 : 0.45 }
                                    Rectangle { width: 5; height: 5; radius: 2.5; color: "#F59E0B"; opacity: tileDelegate.isSelected ? 0.95 : 0.45 }
                                    Rectangle { width: 5; height: 5; radius: 2.5; color: "#10B981"; opacity: tileDelegate.isSelected ? 0.95 : 0.45 }
                                }
                            }

                            // Live Window Preview Stage (fallback to centered app icon when unavailable)
                            Item {
                                id: previewStage
                                anchors.top: miniChrome.bottom
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: tileTitleFooter.top
                                anchors.topMargin: 4
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                anchors.bottomMargin: 4
                                clip: true

                                readonly property int liveThumbRev: (typeof bridge !== "undefined" && bridge && bridge.thumbRevs && tileDelegate.modelData.windowId)
                                                                    ? (bridge.thumbRevs[tileDelegate.modelData.windowId] || 0) : 0
                                readonly property int liveThumbEpoch: (typeof bridge !== "undefined" && bridge) ? bridge.thumbEpoch : 0

                                Image {
                                    id: tileThumb
                                    anchors.fill: parent
                                    asynchronous: false
                                    cache: false
                                    smooth: true
                                    fillMode: Image.PreserveAspectFit
                                    source: (previewStage.liveThumbRev > 0 && tileDelegate.modelData.windowId)
                                            ? ("image://windowthumb/" + tileDelegate.modelData.windowId + "?rev=" + previewStage.liveThumbRev + "_" + previewStage.liveThumbEpoch)
                                            : ""
                                    visible: source.toString().length > 0 && status === Image.Ready && implicitWidth > 4
                                }

                                // Fallback centered App Icon when live preview is unavailable
                                Image {
                                    id: tileIcon
                                    anchors.centerIn: parent
                                    width: 44
                                    height: 44
                                    sourceSize.width: 96
                                    sourceSize.height: 96
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    source: (tileDelegate.modelData.iconUrl && tileDelegate.modelData.iconUrl.length > 0)
                                            ? tileDelegate.modelData.iconUrl : ""
                                    visible: !tileThumb.visible && source.toString().length > 0 && status === Image.Ready
                                }

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 44
                                    height: 44
                                    radius: 12
                                    visible: !tileThumb.visible && !tileIcon.visible
                                    color: tileDelegate.isSelected ? hudWindow.acc.selected_tint : hudWindow.pal.hoverFill
                                    border.color: hudWindow.pal.borderHairline
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: tileDelegate.cardLabel.substring(0, 1).toUpperCase()
                                        color: hudWindow.pal.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 19
                                        font.weight: Font.Bold
                                    }
                                }

                                // Corner App Badge over Live Preview
                                Rectangle {
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 3
                                    width: 22
                                    height: 22
                                    radius: 6
                                    visible: tileThumb.visible && tileIcon.source.toString().length > 0
                                    color: hudWindow.isDark ? Qt.rgba(16/255, 16/255, 18/255, 0.78) : Qt.rgba(1, 1, 1, 0.86)
                                    border.color: hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.12)
                                    border.width: 1

                                    Image {
                                        anchors.fill: parent
                                        anchors.margins: 3
                                        sourceSize.width: 48
                                        sourceSize.height: 48
                                        fillMode: Image.PreserveAspectFit
                                        source: tileIcon.source
                                    }
                                }
                            }

                            // Compact tile title footer
                            Text {
                                id: tileTitleFooter
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                anchors.bottomMargin: 7
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                text: tileDelegate.cardLabel
                                color: tileDelegate.isSelected ? hudWindow.pal.textPrimary : hudWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: tileDelegate.isSelected ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                }
            }

            // Bottom Active Window Details + Subtle Keycap Hints
            Item {
                width: parent.width
                height: 30

                Row {
                    anchors.left: parent.left
                    anchors.right: keyHintsRow.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Rectangle {
                        id: appIdPill
                        height: 22
                        width: appIdTxt.implicitWidth + 14
                        radius: 7
                        anchors.verticalCenter: parent.verticalCenter
                        visible: appIdTxt.text.length > 0
                        color: hudWindow.acc.selected_tint
                        border.color: hudWindow.acc.primary
                        border.width: 1

                        Text {
                            id: appIdTxt
                            anchors.centerIn: parent
                            text: {
                                if (typeof bridge === "undefined" || !bridge || !bridge.alttabEntries || bridge.alttabEntries.length === 0) return "";
                                var idx = Math.max(0, Math.min(bridge.alttabEntries.length - 1, bridge.alttabIndex));
                                return bridge.alttabEntries[idx].appId || "";
                            }
                            color: hudWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }

                    Text {
                        width: Math.max(40, parent.width - (appIdPill.visible ? appIdPill.width + 8 : 0))
                        anchors.verticalCenter: parent.verticalCenter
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

                Row {
                    id: keyHintsRow
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Repeater {
                        model: ["← →", "Tab", "Esc"]
                        delegate: Rectangle {
                            required property string modelData
                            height: 20
                            width: hintTxt.implicitWidth + 10
                            radius: 5
                            color: hudWindow.isDark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
                            border.color: hudWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                id: hintTxt
                                anchors.centerIn: parent
                                text: modelData
                                color: hudWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }
                        }
                    }
                }
            }
        }
    }
}
