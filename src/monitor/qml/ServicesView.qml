// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ServicesView.qml — Supervised Platform Daemons Table
// Matches mon_services_mockup: Running / Not running, Restart only when allowed
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: svcRoot
    required property var appWin

    readonly property int colStatusW: 112
    readonly property int colPidW: 66
    readonly property int colProtectionW: 94

    readonly property int runningCount: {
        var svcs = monitorBridge.services
        var c = 0
        for (var i = 0; i < svcs.length; ++i) {
            if (svcs[i].active) ++c
        }
        return c
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Services Table Header Row
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: "transparent"

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: appWin.pal.borderHairline
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 12

                Text {
                    objectName: "svcRoleHeader"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 120
                    text: "Service"
                    color: appWin.pal.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
                Text {
                    Layout.preferredWidth: svcRoot.colStatusW
                    text: "Status"
                    color: appWin.pal.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
                Text {
                    objectName: "svcPidHeader"
                    Layout.preferredWidth: svcRoot.colPidW
                    text: "PID"
                    color: appWin.pal.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                }
                Text {
                    Layout.preferredWidth: svcRoot.colProtectionW
                    text: "Protection"
                    color: appWin.pal.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                }
            }
        }

        ListView {
            id: svcsList
            objectName: "svcsList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: monitorBridge.services
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                width: 5
            }

            delegate: Rectangle {
                width: svcsList.width
                height: 44
                color: rowHover.containsMouse ? appWin.pal.hoverFill : "transparent"

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: appWin.pal.borderSubtle
                }

                MouseArea {
                    id: rowHover
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.NoButton
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 12

                    // Icon + Service Name + Role subtitle
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 120
                        spacing: 10

                        MonitorVectorIcon {
                            name: modelData.isProtected ? "shield-protected" : "daemon"
                            size: 16
                            color: modelData.isProtected ? appWin.accentColor : appWin.pal.textSecondary
                            Layout.alignment: Qt.AlignVCenter
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: modelData.name
                                color: appWin.pal.textPrimary
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: modelData.role
                                color: appWin.pal.textSecondary
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                    }

                    // Status dot + Running / Not running
                    Row {
                        Layout.preferredWidth: svcRoot.colStatusW
                        spacing: 6
                        Layout.alignment: Qt.AlignVCenter

                        Rectangle {
                            width: 6
                            height: 6
                            radius: 3
                            color: modelData.active ? appWin.pal.success : appWin.pal.textDisabled
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            text: modelData.active ? "Running" : "Not running"
                            color: modelData.active ? appWin.pal.textPrimary : appWin.pal.textSecondary
                            font.pixelSize: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    // PID or —
                    Text {
                        Layout.preferredWidth: svcRoot.colPidW
                        text: (modelData.active && modelData.pid > 0) ? String(modelData.pid) : "—"
                        color: appWin.pal.textSecondary
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignRight
                        Layout.alignment: Qt.AlignVCenter
                    }

                    // Protection or Restart (only if serviced really allows it)
                    Item {
                        Layout.preferredWidth: svcRoot.colProtectionW
                        Layout.preferredHeight: 24
                        Layout.alignment: Qt.AlignVCenter

                        readonly property bool restartAllowed: !modelData.isProtected && (modelData.canRestart === true)

                        Rectangle {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            visible: parent.restartAllowed
                            width: 66
                            height: 22
                            radius: 6
                            color: rstMa.pressed ? appWin.pal.pressedFill : (rstMa.containsMouse ? appWin.pal.hoverFill : "transparent")
                            border.color: appWin.pal.borderHairline
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                text: "Restart"
                                color: appWin.pal.textPrimary
                                font.pixelSize: 10
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: rstMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: monitorBridge.restartService(modelData.name)
                            }
                        }

                        Text {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            visible: !parent.restartAllowed
                            text: modelData.isProtected ? "Protected" : "—"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }

        // Bottom Services Summary Strip
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 28
            color: appWin.pal.bgSidebar

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: appWin.pal.borderHairline
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                text: monitorBridge.services.length + " shown · " + svcRoot.runningCount + " running · " + (monitorBridge.services.length - svcRoot.runningCount) + " not running"
                color: appWin.pal.textSecondary
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
    }
}
