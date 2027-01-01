// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import "showTheme.js" as SlideTheme

Item {
    id: presentation
    anchors.fill: parent

    readonly property var tips: [
        {
            title: qsTr("Tinexus OS"),
            body: qsTr("Setting things up — this usually takes just a few minutes.")
        },
        {
            title: qsTr("JellyFluid & Aura"),
            body: qsTr("Warm Dusk and Daylight surfaces designed to stay calm and readable.")
        },
        {
            title: qsTr("TArk Compositor (Tinexus-comps)"),
            body: qsTr("Dual-Kawase blur and multi-monitor layouts powered by wlroots-0.19.")
        },
        {
            title: qsTr("Press Alt+Space anytime"),
            body: qsTr("Search apps, files, and settings — supervised by tinexus-serviced with zero telemetry.")
        }
    ]

    Rectangle {
        anchors.fill: parent
        color: SlideTheme.bg
        clip: true

        Image {
            anchors.fill: parent
            source: "slide-bg.jpg"
            sourceSize: Qt.size(960, 540)
            fillMode: Image.PreserveAspectCrop
            smooth: true
            scale: 1.04
            transformOrigin: Item.Center
            Accessible.ignored: true

            SequentialAnimation on scale {
                running: presentation.visible
                loops: Animation.Infinite
                NumberAnimation { from: 1.04; to: 1.09; duration: 16000; easing.type: Easing.InOutSine }
                NumberAnimation { from: 1.09; to: 1.04; duration: 16000; easing.type: Easing.InOutSine }
            }
        }

        // Calm uniform veil so the centered logo and single rotating message stay effortlessly readable
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(0.03, 0.04, 0.06, 0.42) }
                GradientStop { position: 0.55; color: Qt.rgba(0.03, 0.04, 0.06, 0.58) }
                GradientStop { position: 1.0; color: Qt.rgba(0.03, 0.04, 0.06, 0.80) }
            }
        }

        // Steady centered logo anchored across the entire installation (no jumping deck layouts)
        Column {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -10
            width: Math.min(parent.width - 72, 660)
            spacing: 22

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                source: "tinexus-logo.png"
                sourceSize: Qt.size(96, 96)
                width: 92
                height: 92
                fillMode: Image.PreserveAspectFit
                smooth: true
                scale: 1.0

                SequentialAnimation on scale {
                    running: presentation.visible
                    loops: Animation.Infinite
                    NumberAnimation { from: 1.0; to: 1.035; duration: 4000; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1.035; to: 1.0; duration: 4000; easing.type: Easing.InOutSine }
                }
            }

            SwipeView {
                id: view
                width: parent.width
                height: 96
                currentIndex: indicator.currentIndex

                Repeater {
                    model: presentation.tips

                    delegate: Item {
                        id: tipItem
                        required property int index
                        required property var modelData
                        readonly property bool isActive: view.currentIndex === tipItem.index

                        Column {
                            anchors.centerIn: parent
                            width: parent.width
                            spacing: 10
                            opacity: tipItem.isActive ? 1.0 : 0.0
                            transform: Translate {
                                y: tipItem.isActive ? 0 : 10
                                Behavior on y { NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }
                            }
                            Behavior on opacity { NumberAnimation { duration: 320; easing.type: Easing.OutCubic } }

                            Text {
                                width: parent.width
                                text: tipItem.modelData.title
                                color: "#F4F2ED"
                                font.family: "Inter"
                                font.pixelSize: 26
                                font.weight: Font.DemiBold
                                horizontalAlignment: Text.AlignHCenter
                            }

                            Text {
                                width: parent.width
                                text: tipItem.modelData.body
                                wrapMode: Text.WordWrap
                                color: "#D8D6D0"
                                font.family: "Inter"
                                font.pixelSize: 14
                                lineHeight: 1.45
                                horizontalAlignment: Text.AlignHCenter
                            }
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
            anchors.bottomMargin: 20
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            delegate: Rectangle {
                required property int index
                readonly property bool isCurrent: index === indicator.currentIndex
                implicitWidth: isCurrent ? 20 : 5
                implicitHeight: 4
                radius: 2
                color: isCurrent ? SlideTheme.accent : Qt.rgba(1.0, 1.0, 1.0, 0.28)

                Behavior on color {
                    ColorAnimation { duration: 220; easing.type: Easing.OutCubic }
                }
            }
        }

        Timer {
            interval: 5500
            running: presentation.visible
            repeat: true
            onTriggered: {
                view.currentIndex = (view.currentIndex + 1) % view.count
            }
        }
    }
}
