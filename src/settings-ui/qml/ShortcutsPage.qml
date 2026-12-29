// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property string activeRecordingAction: typeof bridge !== "undefined" ? bridge.recordingShortcutAction : ""
    readonly property var allShortcuts: (typeof bridge !== "undefined" && bridge.shortcuts) ? bridge.shortcuts : []

    onVisibleChanged: {
        if (!visible && activeRecordingAction.length > 0 && typeof bridge !== "undefined") {
            bridge.cancelShortcutRecording()
        }
    }

    function shortcutsForCategory(catName) {
        var out = []
        for (var i = 0; i < root.allShortcuts.length; i++) {
            if (root.allShortcuts[i].category === catName) {
                out.push(root.allShortcuts[i])
            }
        }
        return out
    }

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── Header Banner Card ─────────────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: headerRow.implicitHeight + 24

            RowLayout {
                id: headerRow
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                Rectangle {
                    width: 38
                    height: 38
                    radius: 10
                    color: root.acc.selected_tint
                    border.color: root.acc.primary
                    border.width: 1

                    Image {
                        width: 20
                        height: 20
                        anchors.centerIn: parent
                        sourceSize: Qt.size(20, 20)
                        fillMode: Image.PreserveAspectFit
                        source: "image://tinexus/input-keyboard-symbolic?color=" + encodeURIComponent(root.acc.primary)
                    }
                }

                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true
                    Layout.minimumWidth: 140

                    Text {
                        text: "Keyboard Shortcuts"
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(14)
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: root.activeRecordingAction.length > 0
                              ? "Press the new key combination now (Esc to cancel)..."
                              : "Click a row to customize its shortcut"
                        color: root.activeRecordingAction.length > 0 ? root.acc.primary : root.pal.textSecondary
                        font.pixelSize: Theme.sp(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                TinexusButton {
                    text: "Reset Defaults"
                    iconName: "view-refresh-symbolic"
                    onClicked: if (typeof bridge !== "undefined") bridge.resetShortcuts()
                }
            }
        }

        // ── Keyboard & Touchpad Behavior ───────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: kbBehaviorCol.implicitHeight

            ColumnLayout {
                id: kbBehaviorCol
                anchors.fill: parent
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.topMargin: 11
                    Layout.bottomMargin: 11
                    spacing: 12

                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        Layout.minimumWidth: 160

                        Text {
                            text: "Num Lock at startup"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            text: "Preserves state across sign-in, lock, and unlock (first boot: On)"
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                    }

                    TinexusComboBox {
                        id: numLockCombo
                        model: ["Last state", "On", "Off"]
                        currentIndex: {
                            if (typeof bridge === "undefined") return 0
                            if (bridge.numLockStartup === "on") return 1
                            if (bridge.numLockStartup === "off") return 2
                            return 0
                        }
                        onActivated: (idx) => {
                            if (typeof bridge === "undefined") return
                            bridge.numLockStartup = (idx === 1 ? "on" : (idx === 2 ? "off" : "last"))
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    height: 1
                    color: root.pal.borderSubtle
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.topMargin: 11
                    Layout.bottomMargin: 11
                    spacing: 12

                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        Layout.minimumWidth: 160

                        Text {
                            text: "Disable touchpad while typing"
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            text: "Palm rejection (applies right away). Turn off to move cursor while typing."
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                    }

                    TinexusSwitch {
                        id: dwtSwitch
                        checked: (typeof bridge !== "undefined") ? bridge.disableWhileTyping : true
                        onToggled: (val) => {
                            if (typeof bridge !== "undefined") bridge.disableWhileTyping = val
                        }
                    }
                }
            }
        }

        // ── Grouped Shortcut Categories ────────────────────────────────────
        Repeater {
            model: ["Navigation & System", "Window Management", "Apps & Capture"]

            delegate: ColumnLayout {
                id: categoryBlock
                required property string modelData
                readonly property var items: root.shortcutsForCategory(modelData)

                Layout.fillWidth: true
                spacing: 6
                visible: items.length > 0

                Text {
                    text: categoryBlock.modelData
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: shortCol.implicitHeight

                    ColumnLayout {
                        id: shortCol
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: categoryBlock.items

                            delegate: Rectangle {
                                id: rowItem
                                required property var modelData
                                required property int index

                                readonly property bool isRecording: root.activeRecordingAction === modelData.action
                                readonly property bool isCustomBinding: Boolean(modelData.isCustom)

                                Layout.fillWidth: true
                                height: Math.round(44 * Math.max(1.0, Theme.fontScale))
                                color: isRecording
                                       ? root.acc.selected_tint
                                       : (rowMouse.containsMouse ? root.pal.hoverFill : "transparent")
                                focus: isRecording

                                onActiveFocusChanged: {
                                    if (!activeFocus && rowItem.isRecording && typeof bridge !== "undefined") {
                                        bridge.cancelShortcutRecording()
                                    }
                                }

                                Keys.onPressed: (event) => {
                                    if (!rowItem.isRecording || typeof bridge === "undefined") return
                                    event.accepted = true
                                    bridge.applyCapturedShortcut(rowItem.modelData.action, event.key, event.modifiers)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 16
                                    spacing: 12

                                    // Description on the left for consistent vertical scanning
                                    Text {
                                        text: rowItem.modelData.desc
                                        color: rowItem.isRecording ? root.acc.primary : root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: rowItem.isRecording ? Font.Medium : Font.Normal
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        visible: rowMouse.containsMouse && !rowItem.isRecording
                                        text: "Edit"
                                        color: root.acc.primary
                                        font.pixelSize: Theme.sp(11)
                                        font.weight: Font.Medium
                                    }

                                    // Keycaps Pill Container on the right
                                    Row {
                                        spacing: 4
                                        Layout.alignment: Qt.AlignVCenter
                                        visible: !rowItem.isRecording

                                        Repeater {
                                            model: rowItem.modelData.keys

                                            delegate: Rectangle {
                                                required property string modelData
                                                width: Math.max(26, keyText.implicitWidth + 12)
                                                height: Math.round(22 * Math.max(1.0, Theme.fontScale * 0.92))
                                                radius: 5
                                                color: rowItem.isCustomBinding ? root.acc.selected_tint : root.pal.bgSidebar
                                                border.color: rowItem.isCustomBinding ? root.acc.primary : root.pal.borderHairline
                                                border.width: 1

                                                Text {
                                                    id: keyText
                                                    anchors.centerIn: parent
                                                    text: modelData
                                                    color: rowItem.isCustomBinding ? root.acc.primary : root.pal.textPrimary
                                                    font.pixelSize: Theme.sp(11)
                                                    font.weight: Font.Medium
                                                }
                                            }
                                        }
                                    }

                                    // Recording prompt badge
                                    Rectangle {
                                        visible: rowItem.isRecording
                                        width: recText.implicitWidth + 20
                                        height: 24
                                        radius: 5
                                        color: root.acc.selected_tint
                                        border.color: root.acc.primary
                                        border.width: 1

                                        Text {
                                            id: recText
                                            anchors.centerIn: parent
                                            text: "Press keys..."
                                            color: root.acc.primary
                                            font.pixelSize: Theme.sp(11)
                                            font.weight: Font.DemiBold
                                        }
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
                                            bridge.beginShortcutRecording(rowItem.modelData.action)
                                            rowItem.forceActiveFocus()
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 16
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: root.pal.borderSubtle
                                    visible: rowItem.index < categoryBlock.items.length - 1
                                }
                            }
                        }
                    }
                }
            }
        }

        Item { height: 14 }
    }
}
