// ============================================================================
// ServicesView.qml — Supervised Platform Daemons Table (Responsive + Safe)
// ============================================================================
import QtQuick
import QtQuick.Layouts

Item {
    id: svcRoot
    required property var appWin

    readonly property int colNameW: appWin.width < 860 ? 142 : 182
    readonly property int colPidW: 82
    readonly property int colStatusW: 78
    readonly property int colActionW: 76

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: "Supervised Platform Services (tinexus-serviced)"
                color: appWin.pal.textPrimary
                font.pixelSize: 13
                font.weight: Font.DemiBold
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Text {
                text: monitorBridge.services.length + " Daemons"
                color: appWin.pal.textSecondary
                font.pixelSize: 12
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 10
            color: appWin.pal.bgCard
            border.color: appWin.pal.borderHairline
            border.width: 1
            clip: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    height: 32
                    color: appWin.pal.bgSidebar

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: appWin.pal.borderHairline
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8

                        Text {
                            Layout.preferredWidth: svcRoot.colNameW
                            text: "Service Name"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "svcRoleHeader"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 60
                            text: "Role & Architecture Layer"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "svcPidHeader"
                            Layout.preferredWidth: svcRoot.colPidW
                            text: "Process ID"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.preferredWidth: svcRoot.colStatusW
                            text: "Status"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.preferredWidth: svcRoot.colActionW
                            text: "Action"
                            color: appWin.pal.textSecondary
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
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

                    delegate: Rectangle {
                        width: svcsList.width
                        height: 36
                        color: index % 2 === 0 ? "transparent" : (appWin.isDark ? Qt.rgba(1, 1, 1, 0.018) : Qt.rgba(0, 0, 0, 0.02))

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8

                            RowLayout {
                                Layout.preferredWidth: svcRoot.colNameW
                                spacing: 8

                                MonitorVectorIcon {
                                    name: modelData.isProtected ? "shield-protected" : "daemon"
                                    size: 14
                                    color: modelData.isProtected ? appWin.accentColor : appWin.pal.textSecondary
                                    Layout.alignment: Qt.AlignVCenter
                                }

                                Text {
                                    text: modelData.name
                                    color: appWin.pal.textPrimary
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 60
                                text: modelData.role
                                color: appWin.pal.textSecondary
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.preferredWidth: svcRoot.colPidW
                                text: modelData.pidStr
                                color: modelData.active ? appWin.accentColor : appWin.pal.textDisabled
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                Layout.preferredWidth: svcRoot.colStatusW
                                Layout.preferredHeight: 20
                                radius: 10
                                color: modelData.active
                                       ? Qt.rgba(appWin.pal.success.r, appWin.pal.success.g, appWin.pal.success.b, 0.14)
                                       : Qt.rgba(appWin.pal.warning.r, appWin.pal.warning.g, appWin.pal.warning.b, 0.14)
                                border.color: modelData.active ? appWin.pal.success : appWin.pal.warning
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.status
                                    color: modelData.active ? appWin.pal.success : appWin.pal.warning
                                    font.pixelSize: 10
                                    font.weight: Font.Bold
                                }
                            }

                            Rectangle {
                                id: restartBtn
                                readonly property bool restartEnabled: !modelData.isProtected && (modelData.canRestart === true)
                                Layout.preferredWidth: svcRoot.colActionW
                                Layout.preferredHeight: 24
                                radius: 6
                                color: !restartBtn.restartEnabled ? "transparent" : (rstMa.containsMouse ? appWin.pal.pressedFill : appWin.pal.hoverFill)
                                border.color: appWin.pal.borderHairline
                                border.width: 1
                                opacity: restartBtn.restartEnabled ? 1.0 : 0.45

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData.isProtected ? "Protected" : (modelData.canRestart === true ? "Restart" : "Managed")
                                    color: restartBtn.restartEnabled ? appWin.pal.textPrimary : appWin.pal.textDisabled
                                    font.pixelSize: 10
                                    font.weight: Font.Medium
                                }

                                MouseArea {
                                    id: rstMa
                                    anchors.fill: parent
                                    enabled: restartBtn.restartEnabled
                                    hoverEnabled: true
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: monitorBridge.restartService(modelData.name)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
