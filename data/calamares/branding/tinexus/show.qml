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

        // Translucent vertical scrim for crisp contrast across the entire liquid-glass backdrop
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0.04, 0.05, 0.07, 0.34) }
                GradientStop { position: 0.52; color: Qt.rgba(0.04, 0.05, 0.07, 0.52) }
                GradientStop { position: 1.0; color: Qt.rgba(0.04, 0.05, 0.07, 0.78) }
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
                    height: slide1Col.implicitHeight + 60
                    radius: 20
                    color: Qt.rgba(0.07, 0.07, 0.09, 0.54)
                    border.width: 1
                    border.color: Qt.rgba(1.0, 1.0, 1.0, 0.14)

                    Column {
                        id: slide1Col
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
                            font.pixelSize: 28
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
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 96, 560)
                    height: slide2Col.implicitHeight + 64
                    radius: 20
                    color: Qt.rgba(0.07, 0.07, 0.09, 0.54)
                    border.width: 1
                    border.color: Qt.rgba(1.0, 1.0, 1.0, 0.14)

                    Column {
                        id: slide2Col
                        anchors.centerIn: parent
                        spacing: 14
                        width: parent.width - 56

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            radius: 10
                            color: Qt.rgba(0.31, 0.53, 0.92, 0.18)
                            border.width: 1
                            border.color: Qt.rgba(0.31, 0.53, 0.92, 0.42)
                            implicitWidth: eyebrow2.implicitWidth + 24
                            implicitHeight: 26

                            Text {
                                id: eyebrow2
                                anchors.centerIn: parent
                                text: qsTr("DESIGN SYSTEM")
                                color: "#8AB4F8"
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                font.letterSpacing: 1.1
                            }
                        }

                        Text {
                            text: qsTr("JellyFluid & Aura Interface")
                            width: parent.width
                            color: "#F4F2ED"
                            font.family: "Inter"
                            font.pixelSize: 28
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            text: qsTr("Layered Dusk and Daylight palettes, refined typography, and fluid Qt Quick controls.")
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
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 96, 560)
                    height: slide3Col.implicitHeight + 64
                    radius: 20
                    color: Qt.rgba(0.07, 0.07, 0.09, 0.54)
                    border.width: 1
                    border.color: Qt.rgba(1.0, 1.0, 1.0, 0.14)

                    Column {
                        id: slide3Col
                        anchors.centerIn: parent
                        spacing: 14
                        width: parent.width - 56

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            radius: 10
                            color: Qt.rgba(0.29, 0.87, 0.50, 0.16)
                            border.width: 1
                            border.color: Qt.rgba(0.29, 0.87, 0.50, 0.40)
                            implicitWidth: eyebrow3.implicitWidth + 24
                            implicitHeight: 26

                            Text {
                                id: eyebrow3
                                anchors.centerIn: parent
                                text: qsTr("WAYLAND COMPOSITOR")
                                color: "#6EE7B7"
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                font.letterSpacing: 1.1
                            }
                        }

                        Text {
                            text: qsTr("TArk Compositor")
                            width: parent.width
                            color: "#F4F2ED"
                            font.family: "Inter"
                            font.pixelSize: 28
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            text: qsTr("Tinexus OS · TArk — wlroots-0.19 compositor with Dual-Kawase blur and multi-monitor support.")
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
                Rectangle {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 96, 560)
                    height: slide4Col.implicitHeight + 64
                    radius: 20
                    color: Qt.rgba(0.07, 0.07, 0.09, 0.54)
                    border.width: 1
                    border.color: Qt.rgba(1.0, 1.0, 1.0, 0.14)

                    Column {
                        id: slide4Col
                        anchors.centerIn: parent
                        spacing: 14
                        width: parent.width - 56

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            radius: 10
                            color: Qt.rgba(0.98, 0.75, 0.14, 0.16)
                            border.width: 1
                            border.color: Qt.rgba(0.98, 0.75, 0.14, 0.40)
                            implicitWidth: eyebrow4.implicitWidth + 24
                            implicitHeight: 26

                            Text {
                                id: eyebrow4
                                anchors.centerIn: parent
                                text: qsTr("FAST & PRIVATE")
                                color: "#FCD34D"
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                                font.letterSpacing: 1.1
                            }
                        }

                        Text {
                            text: qsTr("Alt+Space & Pure C++20 Core")
                            width: parent.width
                            color: "#F4F2ED"
                            font.family: "Inter"
                            font.pixelSize: 28
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                        }

                        Text {
                            text: qsTr("Press Alt+Space for the liquid-drop search capsule.\nSupervised by tinexus-serviced with zero telemetry.")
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
