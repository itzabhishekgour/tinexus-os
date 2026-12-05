// ============================================================================
// FilesSidebar.qml — Left Favorites, Locations & External Storage Sidebar
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: sidebarRoot
    required property var appWin

    Layout.preferredWidth: 204
    Layout.fillHeight: true
    color: appWin.sidebarBg

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: appWin.borderSubtle
    }

    Item {
        anchors.fill: parent
        clip: true

        ScrollView {
            id: sidebarScroll
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            anchors.topMargin: 10
            anchors.bottomMargin: 8
            clip: true
            contentWidth: availableWidth

            Column {
                id: sidebarCol
                width: sidebarScroll.availableWidth
                spacing: 2

                Repeater {
                    model: typeof bridge !== "undefined" ? bridge.sidebarLocations : []

                    delegate: Item {
                        width: sidebarCol.width
                        height: modelData.isHeader ? 24 : 32

                        // Section Header
                        Text {
                            visible: modelData.isHeader
                            anchors.left: parent.left
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            color: "#86868B"
                            font.family: "Inter"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }

                        // Interactive Sidebar Item
                        Rectangle {
                            id: sidebarItemRect
                            visible: !modelData.isHeader
                            anchors.fill: parent
                            radius: 8
                            readonly property bool isCurrent: typeof bridge !== "undefined" && bridge.currentPath === modelData.path
                            color: sidebarItemRect.isCurrent ? appWin.accentColor : (sbMouse.pressed ? appWin.pressBg : (sbMouse.containsMouse ? appWin.hoverBg : "transparent"))
                            Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                            MouseArea {
                                id: sbMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && modelData.path) {
                                        bridge.cd(modelData.path)
                                    }
                                }
                            }

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 6
                                spacing: 8
                                anchors.verticalCenter: parent.verticalCenter

                                FileVectorIcon {
                                    iconKind: modelData.iconKind
                                    iconName: modelData.iconName ? modelData.iconName : ""
                                    isDir: true
                                    iconSize: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: modelData.label
                                    color: sidebarItemRect.isCurrent ? appWin.accentBtnText : appWin.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: sidebarItemRect.isCurrent ? Font.Medium : Font.Normal
                                    elide: Text.ElideRight
                                    width: modelData.canEject ? (parent.width - 52) : (parent.width - 28)
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                // 1-click safe Eject button for removable external drives
                                Rectangle {
                                    visible: modelData.canEject === true
                                    width: 22
                                    height: 22
                                    radius: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: ejectMouse.pressed
                                           ? appWin.pressBg
                                           : (ejectMouse.containsMouse ? appWin.hoverBg : "transparent")
                                    ToolTip.visible: ejectMouse.containsMouse
                                    ToolTip.text: modelData.sizeStr && modelData.sizeStr.length > 0
                                                  ? ("Eject " + modelData.label + " (" + modelData.sizeStr + ")")
                                                  : ("Eject " + modelData.label)
                                    ToolTip.delay: 350

                                    Text {
                                        anchors.centerIn: parent
                                        text: "\u23CF"
                                        color: ejectMouse.containsMouse ? appWin.textPrimary : appWin.textSecondary
                                        font.pixelSize: 11
                                    }

                                    MouseArea {
                                        id: ejectMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            mouse.accepted = true
                                            if (typeof bridge !== "undefined") {
                                                bridge.ejectDevice(modelData.path, modelData.deviceNode ? modelData.deviceNode : "")
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
