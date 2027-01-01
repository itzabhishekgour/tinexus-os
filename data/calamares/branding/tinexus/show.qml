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
                    spacing: 16
                    width: Math.min(parent.width - 96, 520)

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
                        text: qsTr("A Wayland-native desktop built for clarity, responsiveness, and control.")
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
                    spacing: 14
                    width: Math.min(parent.width - 96, 520)

                    Text {
                        text: qsTr("Calm, Focused Surfaces")
                        width: parent.width
                        color: SlideTheme.accent
                        font.family: "Inter"
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Layered Dusk and Daylight palettes with smooth Wayland blur and balanced contrast.")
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
                    spacing: 14
                    width: Math.min(parent.width - 96, 520)

                    Text {
                        text: qsTr("Command Palette Launcher")
                        width: parent.width
                        color: SlideTheme.accentAlt
                        font.family: "Inter"
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Press Alt+Space anywhere to open apps, find files, run calculations, and toggle settings.")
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
                    spacing: 14
                    width: Math.min(parent.width - 96, 520)

                    Text {
                        text: qsTr("Native C++20 Core")
                        width: parent.width
                        color: SlideTheme.accentWarm
                        font.family: "Inter"
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Lightweight platform daemons, atomic configuration, and privacy by default.")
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
