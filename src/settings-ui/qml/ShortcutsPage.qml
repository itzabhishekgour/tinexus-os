import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property string activeRecordingAction: typeof bridge !== "undefined" ? bridge.recordingShortcutAction : ""

    onVisibleChanged: {
        if (!visible && activeRecordingAction.length > 0 && typeof bridge !== "undefined") {
            bridge.cancelShortcutRecording()
        }
    }

    ColumnLayout {
        width: Math.min(parent.width - 48, 680)
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 4 }

        // Section Header + Reset Defaults
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6

            ColumnLayout {
                spacing: 2
                Layout.fillWidth: true
                Text {
                    text: "SYSTEM KEYBOARD SHORTCUTS"
                    color: "#86868b"
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
                Text {
                    text: root.activeRecordingAction.length > 0
                          ? "Press the new key combination now (Esc to cancel)..."
                          : "Click any shortcut row to customize its key binding and save live"
                    color: root.activeRecordingAction.length > 0 ? "#0A84FF" : "#6e6e73"
                    font.pixelSize: 11
                }
            }

            MacButton {
                text: "Reset Defaults"
                onClicked: if (typeof bridge !== "undefined") bridge.resetShortcuts()
            }
        }

        // ── Grouped Card: Keyboard Shortcuts ──────────────────────────────
        MacCard {
            Layout.fillWidth: true
            implicitHeight: shortCol.implicitHeight

            ColumnLayout {
                id: shortCol
                anchors.fill: parent
                spacing: 0

                Repeater {
                    model: typeof bridge !== "undefined" ? bridge.shortcuts : []
                    delegate: Rectangle {
                        id: rowItem
                        Layout.fillWidth: true
                        height: 46
                        readonly property bool isRecording: root.activeRecordingAction === modelData.action
                        color: isRecording
                               ? Qt.rgba(10 / 255.0, 132 / 255.0, 255 / 255.0, 0.14)
                               : (rowMouse.containsMouse ? "#0affffff" : "transparent")
                        focus: isRecording

                        Keys.onPressed: (event) => {
                            if (!rowItem.isRecording || typeof bridge === "undefined") return
                            event.accepted = true
                            bridge.applyCapturedShortcut(modelData.action, event.key, event.modifiers)
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 14

                            // Keycaps Pill Container (or Recording Prompt)
                            Row {
                                spacing: 4
                                Layout.alignment: Qt.AlignVCenter
                                visible: !rowItem.isRecording

                                Repeater {
                                    model: modelData.keys
                                    delegate: Rectangle {
                                        width: Math.max(28, keyText.implicitWidth + 12)
                                        height: 22
                                        radius: 4
                                        color: "#323235"
                                        border.color: modelData.isCustom ? "#0A84FF" : "#20ffffff"
                                        border.width: 1

                                        Text {
                                            id: keyText
                                            anchors.centerIn: parent
                                            text: modelData
                                            color: "#f5f5f7"
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                visible: rowItem.isRecording
                                width: recText.implicitWidth + 20
                                height: 24
                                radius: 5
                                color: Qt.rgba(10 / 255.0, 132 / 255.0, 255 / 255.0, 0.25)
                                border.color: "#0A84FF"
                                border.width: 1

                                Text {
                                    id: recText
                                    anchors.centerIn: parent
                                    text: "Press keys..."
                                    color: "#64D2FF"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                            }

                            // Description
                            Text {
                                text: modelData.desc
                                color: rowItem.isRecording ? "#f5f5f7" : "#86868b"
                                font.pixelSize: 12
                                font.weight: Font.Normal
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: rowMouse.containsMouse && !rowItem.isRecording
                                text: "Edit"
                                color: "#0A84FF"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }
                        }

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge === "undefined") return
                                if (rowItem.isRecording) {
                                    bridge.cancelShortcutRecording()
                                } else {
                                    bridge.beginShortcutRecording(modelData.action)
                                    rowItem.forceActiveFocus()
                                }
                            }
                        }

                        // Hairline Separator
                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: "#12ffffff"
                            visible: index < (typeof bridge !== "undefined" ? bridge.shortcuts.length - 1 : 0)
                        }
                    }
                }
            }
        }

        Item { height: 10 }
    }
}
