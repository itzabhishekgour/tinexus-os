// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: root
    width: 460
    height: Math.min(520, Math.max(250, cardCol.implicitHeight + 44))
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    visible: true

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property var sourceList: (typeof bridge !== "undefined" && bridge.items) ? bridge.items : []
    property int selectedIndex: 0

    Shortcut {
        sequence: "Escape"
        onActivated: if (typeof bridge !== "undefined") bridge.cancel()
    }
    Shortcut {
        sequence: "Return"
        onActivated: if (typeof bridge !== "undefined" && sourceList.length > 0) bridge.acceptIndex(selectedIndex)
    }
    Shortcut {
        sequence: "Enter"
        onActivated: if (typeof bridge !== "undefined" && sourceList.length > 0) bridge.acceptIndex(selectedIndex)
    }
    Shortcut {
        sequence: "Up"
        onActivated: {
            if (sourceList.length > 0) {
                selectedIndex = (selectedIndex - 1 + sourceList.length) % sourceList.length
            }
        }
    }
    Shortcut {
        sequence: "Down"
        onActivated: {
            if (sourceList.length > 0) {
                selectedIndex = (selectedIndex + 1) % sourceList.length
            }
        }
    }

    Rectangle {
        id: card
        anchors.fill: parent
        radius: 16
        color: root.pal.bgCard
        border.color: root.pal.borderHairline
        border.width: 1

        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 1
            height: 1
            radius: 15
            color: root.pal.borderSubtle
        }

        ColumnLayout {
            id: cardCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 22
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    width: 40
                    height: 40
                    radius: 10
                    color: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.20 : 0.14)
                    border.color: root.acc.primary
                    border.width: 1

                    Image {
                        anchors.centerIn: parent
                        width: 20
                        height: 20
                        fillMode: Image.PreserveAspectFit
                        source: "file:///usr/share/tinexus/icons/status/video-display.svg"
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "Choose what to share"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Text {
                        text: "Select a screen or window to share with this application"
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            ListView {
                id: listView
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(280, Math.max(64, root.sourceList.length * 60))
                clip: true
                spacing: 8
                model: root.sourceList

                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool isSel: root.selectedIndex === index

                    width: listView.width
                    height: 54
                    radius: 10
                    color: isSel
                        ? Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.22 : 0.14)
                        : (rowMouse.containsMouse ? root.pal.hoverFill : root.pal.bgCard)
                    border.color: isSel ? root.acc.primary : root.pal.borderHairline
                    border.width: isSel ? 1.5 : 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10

                        Image {
                            Layout.preferredWidth: 18
                            Layout.preferredHeight: 18
                            fillMode: Image.PreserveAspectFit
                            source: (modelData.kind === "window")
                                ? "file:///usr/share/tinexus/icons/status/view-app-grid.svg"
                                : "file:///usr/share/tinexus/icons/status/video-display.svg"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                Layout.fillWidth: true
                                text: modelData.title || ""
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.subtitle || ""
                                color: root.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectedIndex = index
                        onDoubleClicked: {
                            root.selectedIndex = index
                            if (typeof bridge !== "undefined") bridge.acceptIndex(index)
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 88
                    height: 34
                    radius: 8
                    color: cancelMouse.containsMouse ? root.pal.hoverFill : "transparent"
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: cancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: if (typeof bridge !== "undefined") bridge.cancel()
                    }
                }

                Rectangle {
                    width: 96
                    height: 34
                    radius: 8
                    color: shareMouse.containsMouse ? Qt.lighter(root.acc.primary, 1.08) : root.acc.primary

                    Text {
                        anchors.centerIn: parent
                        text: "Share"
                        color: root.acc.btn_text
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: shareMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined" && root.sourceList.length > 0) {
                                bridge.acceptIndex(root.selectedIndex)
                            }
                        }
                    }
                }
            }
        }
    }
}
