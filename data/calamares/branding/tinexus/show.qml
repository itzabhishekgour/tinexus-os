// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import "showTheme.js" as SlideTheme

Item {
    id: presentation
    anchors.fill: parent

    Rectangle {
        anchors.fill: parent
        color: SlideTheme.bg

        SwipeView {
            id: view
            anchors.fill: parent
            anchors.bottomMargin: 44
            currentIndex: indicator.currentIndex

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 14
                    width: Math.min(parent.width - 96, 540)

                    Image {
                        source: "tinexus-logo.png"
                        sourceSize: Qt.size(96, 96)
                        width: 88
                        height: 88
                        anchors.horizontalCenter: parent.horizontalCenter
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }

                    Text {
                        text: qsTr("Welcome to Tinexus OS")
                        width: parent.width
                        color: SlideTheme.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Tinexus Platform (\"Aura\") — a Wayland-native desktop built for simplicity, responsiveness, and control.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: SlideTheme.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 14
                        lineHeight: 1.4
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    width: Math.min(parent.width - 96, 540)

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        radius: 10
                        color: SlideTheme.cardBg
                        border.width: 1
                        border.color: SlideTheme.border
                        implicitWidth: eyebrow2.implicitWidth + 24
                        implicitHeight: 26

                        Text {
                            id: eyebrow2
                            anchors.centerIn: parent
                            text: qsTr("DESIGN SYSTEM")
                            color: SlideTheme.accent
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.1
                        }
                    }

                    Text {
                        text: qsTr("JellyFluid & Aura Interface")
                        width: parent.width
                        color: SlideTheme.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Layered Dusk and Daylight palettes, refined typography, and fluid Qt Quick controls crafted for everyday focus.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: SlideTheme.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 14
                        lineHeight: 1.4
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    width: Math.min(parent.width - 96, 540)

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        radius: 10
                        color: SlideTheme.cardBg
                        border.width: 1
                        border.color: SlideTheme.border
                        implicitWidth: eyebrow3.implicitWidth + 24
                        implicitHeight: 26

                        Text {
                            id: eyebrow3
                            anchors.centerIn: parent
                            text: qsTr("WAYLAND COMPOSITOR")
                            color: SlideTheme.accentAlt
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.1
                        }
                    }

                    Text {
                        text: qsTr("Powered by tinexus-comp")
                        width: parent.width
                        color: SlideTheme.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Native wlroots-0.19 compositor with Dual-Kawase blur, hardware auto-detection, smooth animations, and multi-monitor support.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: SlideTheme.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 14
                        lineHeight: 1.4
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    width: Math.min(parent.width - 96, 540)

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        radius: 10
                        color: SlideTheme.cardBg
                        border.width: 1
                        border.color: SlideTheme.border
                        implicitWidth: eyebrow4.implicitWidth + 24
                        implicitHeight: 26

                        Text {
                            id: eyebrow4
                            anchors.centerIn: parent
                            text: qsTr("FAST & PRIVATE")
                            color: SlideTheme.accentWarm
                            font.family: "Inter"
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.1
                        }
                    }

                    Text {
                        text: qsTr("Pure C++20 Core & Alt+Space")
                        width: parent.width
                        color: SlideTheme.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Press Alt+Space to search and launch anything.\nSupervised by tinexus-serviced with atomic TOML config and zero telemetry.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: SlideTheme.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 14
                        lineHeight: 1.4
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }
        }

        PageIndicator {
            id: indicator
            count: view.count
            currentIndex: view.currentIndex
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            delegate: Rectangle {
                required property int index
                readonly property bool isCurrent: index === indicator.currentIndex
                implicitWidth: isCurrent ? 22 : 6
                implicitHeight: 6
                radius: 3
                color: isCurrent ? SlideTheme.accent : SlideTheme.dotInactive

                Behavior on color {
                    ColorAnimation { duration: 150 }
                }
            }
        }

        Timer {
            interval: 5000
            running: presentation.visible
            repeat: true
            onTriggered: {
                view.currentIndex = (view.currentIndex + 1) % view.count
            }
        }
    }
}
