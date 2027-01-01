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

        Image {
            anchors.fill: parent
            source: "slide-bg.jpg"
            sourceSize: Qt.size(960, 540)
            fillMode: Image.PreserveAspectCrop
            smooth: true
            Accessible.ignored: true
        }

        // Translucent vertical scrim so foreground screenshots and text keep crisp contrast
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0.04, 0.05, 0.07, 0.36) }
                GradientStop { position: 0.55; color: Qt.rgba(0.04, 0.05, 0.07, 0.54) }
                GradientStop { position: 1.0; color: Qt.rgba(0.04, 0.05, 0.07, 0.80) }
            }
        }

        SwipeView {
            id: view
            anchors.fill: parent
            anchors.bottomMargin: 44
            currentIndex: indicator.currentIndex

            Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 96, 560)
                    height: welcomeCol.implicitHeight + 56
                    radius: 18
                    color: Qt.rgba(0.07, 0.07, 0.09, 0.58)
                    border.width: 1
                    border.color: Qt.rgba(1.0, 1.0, 1.0, 0.14)

                    Column {
                        id: welcomeCol
                        anchors.centerIn: parent
                        spacing: 14
                        width: parent.width - 56

                        Image {
                            source: "tinexus-logo.png"
                            sourceSize: Qt.size(96, 96)
                            width: 92
                            height: 92
                            anchors.horizontalCenter: parent.horizontalCenter
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }

                        Text {
                            text: qsTr("Welcome to Tinexus OS")
                            width: parent.width
                            color: "#F4F2ED"
                            font.family: "Inter"
                            font.pixelSize: 26
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            text: qsTr("Tinexus Platform (\"Aura\") — a Wayland-native desktop built for simplicity, responsiveness, and control.")
                            width: parent.width
                            wrapMode: Text.WordWrap
                            color: "#DEDCD5"
                            font.family: "Inter"
                            font.pixelSize: 14
                            lineHeight: 1.4
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    width: Math.min(parent.width - 80, 620)

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 448
                        height: 238
                        radius: 12
                        color: Qt.rgba(0.07, 0.07, 0.09, 0.70)
                        border.width: 1
                        border.color: Qt.rgba(1.0, 1.0, 1.0, 0.18)

                        Image {
                            anchors.fill: parent
                            anchors.margins: 4
                            source: "slide-jellyfluid.png"
                            sourceSize: Qt.size(720, 380)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                    }

                    Text {
                        text: qsTr("JellyFluid & Aura Interface")
                        width: parent.width
                        color: "#F4F2ED"
                        font.family: "Inter"
                        font.pixelSize: 22
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Layered Dusk and Daylight palettes, refined typography, and fluid Qt Quick controls.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: "#DEDCD5"
                        font.family: "Inter"
                        font.pixelSize: 13
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    width: Math.min(parent.width - 80, 620)

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 448
                        height: 238
                        radius: 12
                        color: Qt.rgba(0.07, 0.07, 0.09, 0.70)
                        border.width: 1
                        border.color: Qt.rgba(1.0, 1.0, 1.0, 0.18)

                        Image {
                            anchors.fill: parent
                            anchors.margins: 4
                            source: "slide-compositor.png"
                            sourceSize: Qt.size(720, 380)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                    }

                    Text {
                        text: qsTr("TArk Compositor")
                        width: parent.width
                        color: "#F4F2ED"
                        font.family: "Inter"
                        font.pixelSize: 22
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Tinexus OS · TArk — wlroots-0.19 compositor with Dual-Kawase blur and multi-monitor support.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: "#DEDCD5"
                        font.family: "Inter"
                        font.pixelSize: 13
                        horizontalAlignment: Text.AlignHCenter
                    }
                }
            }

            Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 12
                    width: Math.min(parent.width - 80, 620)

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 448
                        height: 238
                        radius: 12
                        color: Qt.rgba(0.07, 0.07, 0.09, 0.70)
                        border.width: 1
                        border.color: Qt.rgba(1.0, 1.0, 1.0, 0.18)

                        Image {
                            anchors.fill: parent
                            anchors.margins: 4
                            source: "slide-launcher.png"
                            sourceSize: Qt.size(720, 380)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }
                    }

                    Text {
                        text: qsTr("Alt+Space Launcher & Pure C++20 Core")
                        width: parent.width
                        color: "#F4F2ED"
                        font.family: "Inter"
                        font.pixelSize: 22
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        text: qsTr("Liquid-drop search capsule, supervised by tinexus-serviced with zero telemetry.")
                        width: parent.width
                        wrapMode: Text.WordWrap
                        color: "#DEDCD5"
                        font.family: "Inter"
                        font.pixelSize: 13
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
            anchors.bottomMargin: 18
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            delegate: Rectangle {
                required property int index
                readonly property bool isCurrent: index === indicator.currentIndex
                implicitWidth: isCurrent ? 22 : 6
                implicitHeight: 6
                radius: 3
                color: isCurrent ? SlideTheme.accent : Qt.rgba(1.0, 1.0, 1.0, 0.30)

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
