// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AuraStatusPopover.qml — Floating Media & Status Dropdown Popover Card
// Positioned directly below the TopBar AuraStatusCapsule using Tinexus Warm
// Frosted Glass (pal.glassTint + 1px borderHairline, radius: 14).
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    readonly property int cardWidth: 420
    readonly property int cardHeight: 84
    readonly property int shadowPad: 18

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool mediaPlaying: typeof bridge !== "undefined" ? bridge.mediaPlaying : false
    readonly property string mediaTitle: typeof bridge !== "undefined" ? bridge.mediaTitle : "No Media Playing"
    readonly property string mediaArtist: typeof bridge !== "undefined" ? bridge.mediaArtist : "No active media player"
    readonly property real mediaProgress: typeof bridge !== "undefined" ? bridge.mediaProgress : 0.0
    readonly property string mediaTimeStr: typeof bridge !== "undefined" ? bridge.mediaTimeStr : "--:--"

    JellyFluid {
        id: popoverCard
        objectName: "auraStatusPopover"
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        materialType: "popover"
        darkMode: root.isDark
        cornerRadius: 14
        fluidOpacity: root.isDark ? 0.86 : 0.92
        shadowEnabled: true
        clip: true

        Item {
            anchors.fill: parent
            anchors.margins: 12

            Row {
                anchors.fill: parent
                spacing: 12

                // Left: Album Art & 4-Bar Audio Visualizer
                Item {
                    width: 52
                    height: parent.height
                    anchors.verticalCenter: parent.verticalCenter

                    Rectangle {
                        id: albumArt
                        width: 40
                        height: 40
                        radius: 9
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.pal.hoverFill
                        border.color: root.pal.borderHairline
                        border.width: 1

                        Image {
                            anchors.centerIn: parent
                            source: "image://icon/media-optical-audio-symbolic?color=" + encodeURIComponent(root.acc.primary)
                            width: 20
                            height: 20
                            fillMode: Image.PreserveAspectFit
                        }
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Repeater {
                            model: [
                                { minH: 4, maxH: 18, dur: 480 },
                                { minH: 6, maxH: 22, dur: 360 },
                                { minH: 3, maxH: 15, dur: 540 },
                                { minH: 5, maxH: 20, dur: 420 }
                            ]

                            delegate: Rectangle {
                                width: 2.5
                                height: modelData.minH
                                radius: 1.25
                                color: root.acc.primary
                                anchors.bottom: parent.bottom

                                SequentialAnimation on height {
                                    running: root.visible && root.mediaPlaying
                                    loops: Animation.Infinite
                                    NumberAnimation { to: modelData.maxH; duration: modelData.dur; easing.type: Easing.InOutSine }
                                    NumberAnimation { to: modelData.minH; duration: modelData.dur; easing.type: Easing.InOutSine }
                                }
                            }
                        }
                    }
                }

                // Center: Track Details & Progress Scrubber
                Column {
                    width: 214
                    height: parent.height
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5

                    Row {
                        width: parent.width
                        spacing: 6

                        Text {
                            id: titleText
                            text: root.mediaTitle
                            color: root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, 134)
                        }

                        Text {
                            text: "• " + root.mediaArtist
                            color: root.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            width: 72
                        }
                    }

                    Item {
                        width: parent.width
                        height: 6

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: 3
                            radius: 1.5
                            color: root.pal.borderSubtle
                        }

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * Math.min(1.0, Math.max(0.0, root.mediaProgress))
                            height: 3
                            radius: 1.5
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: root.acc.primary }
                                GradientStop { position: 1.0; color: root.acc.hover }
                            }
                        }
                    }

                    Text {
                        text: root.mediaTimeStr
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 10
                    }
                }

                // Right: Playback Controls & Close
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Rectangle {
                        width: 24
                        height: 24
                        radius: 12
                        color: prevMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: "image://icon/media-skip-backward-symbolic?color=" +
                                    encodeURIComponent(prevMouse.containsMouse ? root.acc.primary : root.pal.textPrimary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: prevMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.prevMediaTrack();
                            }
                        }
                    }

                    Rectangle {
                        width: 28
                        height: 28
                        radius: 14
                        color: playMouse.containsMouse ? root.acc.hover : root.acc.primary
                        border.color: root.pal.borderHairline
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: (root.mediaPlaying
                                     ? "image://icon/media-playback-pause-symbolic?color="
                                     : "image://icon/media-playback-start-symbolic?color=") + encodeURIComponent(root.acc.btn_text)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: playMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.toggleMediaPlayback();
                            }
                        }
                    }

                    Rectangle {
                        width: 24
                        height: 24
                        radius: 12
                        color: nextMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: "image://icon/media-skip-forward-symbolic?color=" +
                                    encodeURIComponent(nextMouse.containsMouse ? root.acc.primary : root.pal.textPrimary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: nextMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.nextMediaTrack();
                            }
                        }
                    }

                    Rectangle {
                        width: 20
                        height: 20
                        radius: 10
                        color: closeMouse.containsMouse ? root.pal.pressedFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 10
                            height: 10
                            source: "image://icon/window-close-symbolic?color=" +
                                    encodeURIComponent(closeMouse.containsMouse ? root.pal.textPrimary : root.pal.textSecondary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: closeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.setNotchExpanded(false);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
