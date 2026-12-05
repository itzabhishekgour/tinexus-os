// ============================================================================
// MonitorSidebar.qml — Left Telemetry Navigation Sidebar (Theme.qml + SVGs)
// ============================================================================
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: sidebarRoot
    required property var appWin

    Layout.preferredWidth: appWin.width < 840 ? 186 : 208
    Layout.fillHeight: true
    color: appWin.pal.bgSidebar

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: appWin.pal.borderHairline
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 10
        radius: 14
        color: appWin.pal.bgCard
        border.color: appWin.pal.borderHairline
        border.width: 1
        clip: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 10

            // Draggable App Identity Header
            Item {
                Layout.fillWidth: true
                height: 26

                MouseArea {
                    anchors.fill: parent
                    onPressed: appWin.startSystemMove()
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: 8

                    Rectangle {
                        width: 24
                        height: 24
                        radius: 6
                        color: appWin.acc.selected_tint
                        border.color: appWin.pal.borderSubtle
                        border.width: 1
                        Layout.alignment: Qt.AlignVCenter

                        MonitorVectorIcon {
                            anchors.centerIn: parent
                            name: "activity"
                            size: 15
                            color: appWin.accentColor
                        }
                    }

                    Text {
                        text: "Activity Monitor"
                        color: appWin.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        Layout.alignment: Qt.AlignVCenter
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: appWin.pal.borderSubtle
            }

            Text {
                text: "TELEMETRY VIEWS"
                color: appWin.pal.textSecondary
                font.pixelSize: 10
                font.weight: Font.DemiBold
                Layout.leftMargin: 6
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: [
                        { label: "Processes",   icon: "processes",   tab: 0 },
                        { label: "Performance", icon: "performance", tab: 1 },
                        { label: "Services",    icon: "services",    tab: 2 }
                    ]

                    delegate: Rectangle {
                        id: navBtn
                        Layout.fillWidth: true
                        height: 34
                        radius: 8
                        readonly property bool isSelected: appWin.activeTab === modelData.tab
                        color: navBtn.isSelected
                               ? appWin.accentColor
                               : (navMa.pressed ? appWin.pal.pressedFill : (navMa.containsMouse ? appWin.pal.hoverFill : "transparent"))
                        border.color: navBtn.isSelected ? appWin.pal.borderSubtle : "transparent"
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            MonitorVectorIcon {
                                name: modelData.icon
                                size: 15
                                color: navBtn.isSelected ? appWin.accentBtnText : appWin.pal.textSecondary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                text: modelData.label
                                color: navBtn.isSelected ? appWin.accentBtnText : appWin.pal.textPrimary
                                font.pixelSize: 13
                                font.weight: navBtn.isSelected ? Font.DemiBold : Font.Normal
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: navMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: appWin.selectTab(modelData.tab)
                        }
                    }
                }
            }

            Item { Layout.fillHeight: true }

            // Subtle Live Summary Pill at Sidebar Footer
            Rectangle {
                Layout.fillWidth: true
                height: 34
                radius: 8
                color: appWin.pal.bgCanvas
                border.color: appWin.pal.borderHairline
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 6

                    Rectangle {
                        width: 6
                        height: 6
                        radius: 3
                        color: appWin.pal.success
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: "CPU " + monitorBridge.cpuUsage.toFixed(0) + "%"
                        color: appWin.pal.textPrimary
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Text {
                        text: monitorBridge.cpuTemperatureStr
                        color: appWin.pal.textSecondary
                        font.pixelSize: 10
                    }
                }
            }
        }
    }
}
