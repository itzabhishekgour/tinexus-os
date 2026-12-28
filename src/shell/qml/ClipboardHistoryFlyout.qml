// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// ClipboardHistoryFlyout.qml — Super+V Clipboard History Popover
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 72
    readonly property int cardWidth: 380
    readonly property var entries: (typeof bridge !== "undefined" && bridge.clipboardHistory)
        ? bridge.clipboardHistory : []
    readonly property int entryCount: entries.length
    readonly property int listHeight: entryCount > 0 ? Math.min(316, entryCount * 58) : 132
    readonly property int cardHeight: 62 + listHeight
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    property int selectedRow: 0
    focus: true

    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    function clampSelection() {
        if (entryCount <= 0) {
            selectedRow = 0
        } else if (selectedRow >= entryCount) {
            selectedRow = entryCount - 1
        } else if (selectedRow < 0) {
            selectedRow = 0
        }
    }

    function activateSelected() {
        if (typeof bridge === "undefined" || entryCount <= 0) return
        clampSelection()
        var row = entries[selectedRow]
        if (row && row.index !== undefined) {
            bridge.selectClipboardEntry(row.index)
        }
    }

    onEntryCountChanged: clampSelection()

    Component.onCompleted: {
        selectedRow = 0
        forceActiveFocus()
    }

    Keys.onUpPressed: (event) => {
        if (entryCount > 0) {
            selectedRow = Math.max(0, selectedRow - 1)
            clipList.positionViewAtIndex(selectedRow, ListView.Contain)
        }
        event.accepted = true
    }

    Keys.onDownPressed: (event) => {
        if (entryCount > 0) {
            selectedRow = Math.min(entryCount - 1, selectedRow + 1)
            clipList.positionViewAtIndex(selectedRow, ListView.Contain)
        }
        event.accepted = true
    }

    Keys.onReturnPressed: (event) => {
        activateSelected()
        event.accepted = true
    }

    Keys.onEnterPressed: (event) => {
        activateSelected()
        event.accepted = true
    }

    Keys.onEscapePressed: (event) => {
        if (typeof bridge !== "undefined") bridge.closeAllFlyouts()
        event.accepted = true
    }

    function formatBytes(b) {
        if (b < 1024) return b + " B"
        if (b < 1048576) return Math.round(b / 102.4) / 10 + " KB"
        return Math.round(b / 104857.6) / 10 + " MB"
    }

    Item {
        id: glassCard
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        transform: Translate {
            y: clipGlass.openOffsetY
        }

        JellyFluid {
            id: clipGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            jellyEnabled: true
            jellyOpen: typeof bridge !== "undefined" && bridge && bridge.clipboardHistoryOpen
            openEdge: "top"
            elevation: 2
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "ClipboardHistoryFlyout"
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.jelly.pad
            spacing: Theme.jelly.spaceSm

            // ── Header ───────────────────────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: Theme.jelly.headerHeight
                Layout.minimumHeight: Theme.jelly.headerHeight
                Layout.leftMargin: Theme.jelly.headerInsetX
                Layout.rightMargin: Theme.jelly.headerInsetX
                spacing: 8

                Text {
                    text: "Clipboard History"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: Theme.jelly.headerTitlePx
                    font.bold: true
                }

                Rectangle {
                    visible: root.entryCount > 0
                    width: countLbl.implicitWidth + 12
                    height: 18
                    radius: 9
                    color: root.acc.selected_tint
                    border.color: root.acc.primary
                    border.width: 1

                    Text {
                        id: countLbl
                        anchors.centerIn: parent
                        text: root.entryCount + (root.entryCount === 1 ? " item" : " items")
                        color: root.acc.primary
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    visible: root.entryCount > 0
                    width: clearBtnTxt.implicitWidth + 14
                    height: 24
                    radius: 6
                    color: clearClipMouse.pressed
                        ? root.pal.pressedFill
                        : (clearClipMouse.containsMouse ? root.pal.hoverFill : root.pal.borderSubtle)

                    Text {
                        id: clearBtnTxt
                        anchors.centerIn: parent
                        text: "Clear All"
                        color: clearClipMouse.containsMouse ? root.pal.error : root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: clearClipMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.clearClipboardHistory()
                        }
                    }
                }
            }

            // ── Clipboard Entries List ───────────────────────────────
            ListView {
                id: clipList
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 6
                clip: true
                visible: root.entryCount > 0
                boundsBehavior: Flickable.StopAtBounds
                model: root.entries

                delegate: Rectangle {
                    width: clipList.width
                    height: 52
                    radius: Theme.jelly.radiusRow
                    readonly property bool isSelected: index === root.selectedRow
                    color: isSelected
                        ? root.acc.selected_tint
                        : (itemMouse.containsMouse ? root.pal.hoverFill : root.pal.glassRowBg)
                    border.color: isSelected ? root.acc.primary : root.pal.glassRowBorder
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 10

                        Rectangle {
                            width: 30
                            height: 30
                            radius: 7
                            color: isSelected ? root.acc.primary : root.pal.hoverFill

                            Image {
                                anchors.centerIn: parent
                                width: 15
                                height: 15
                                fillMode: Image.PreserveAspectFit
                                source: "image://icon/" + (modelData.isImage
                                    ? "image-x-generic-symbolic"
                                    : (modelData.isUri ? "folder-symbolic" : "edit-paste-symbolic")) +
                                    "?color=" + encodeURIComponent(isSelected ? root.acc.btn_text : root.acc.primary)
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                Layout.fillWidth: true
                                text: modelData.summary && modelData.summary.length > 0
                                    ? modelData.summary
                                    : (modelData.mime || "Clipboard Item")
                                textFormat: Text.PlainText
                                color: root.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: (modelData.mime || "text/plain") + "  •  " + root.formatBytes(modelData.bytes || 0) +
                                      (index === 0 ? "  •  Latest" : "")
                                textFormat: Text.PlainText
                                color: root.pal.glassTextSecondary
                                font.family: "Inter"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }
                    }

                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: root.selectedRow = index
                        onClicked: {
                            root.selectedRow = index
                            if (typeof bridge !== "undefined") {
                                bridge.selectClipboardEntry(modelData.index)
                            }
                        }
                    }
                }
            }

            // ── Empty State ──────────────────────────────────────────
            Rectangle {
                visible: root.entryCount === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.jelly.radiusRow
                color: root.pal.glassRowBg
                border.color: root.pal.glassRowBorder
                border.width: 1

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 6
                    width: parent.width - 32

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        width: 24
                        height: 24
                        fillMode: Image.PreserveAspectFit
                        source: "image://icon/edit-paste-symbolic?color=" + encodeURIComponent(root.pal.glassTextSecondary)
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Clipboard History is Empty"
                        color: root.pal.glassTextSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: "Copy text, files, or images and press Super + V to paste from history."
                        color: root.pal.glassTextSecondary
                        font.family: "Inter"
                        font.pixelSize: 10
                    }
                }
            }
        }
    }
}
