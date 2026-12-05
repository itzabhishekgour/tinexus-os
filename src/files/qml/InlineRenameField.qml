// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// InlineRenameField.qml — Shared Inline Rename TextInput Overlay
// ============================================================================
import QtQuick

Rectangle {
    id: renameBox
    required property var appWin
    required property var focusReturnTarget
    required property bool viewActive
    required property string itemPath
    required property string itemName
    required property bool isDir
    property int horizontalAlign: Text.AlignLeft

    readonly property bool isRenaming: renameBox.viewActive &&
                                       typeof bridge !== "undefined" &&
                                       bridge.inlineRenamePath !== "" &&
                                       bridge.inlineRenamePath === renameBox.itemPath
    visible: isRenaming
    z: 25
    radius: 5
    color: appWin.inputBg
    border.color: appWin.accentColor
    border.width: 1.5

    property bool cancelled: false

    function commitOrCancel(commit) {
        if (renameBox.cancelled) return;
        renameBox.cancelled = true;
        if (typeof bridge !== "undefined") {
            if (commit) bridge.commitInlineRename(editField.text);
            else bridge.cancelInlineRename();
        }
        if (renameBox.focusReturnTarget) {
            renameBox.focusReturnTarget.forceActiveFocus();
        }
    }

    onVisibleChanged: {
        if (visible) {
            cancelled = false;
            editField.text = renameBox.itemName;
            Qt.callLater(function() {
                if (!renameBox.visible) return;
                editField.forceActiveFocus();
                const dot = renameBox.itemName.lastIndexOf(".");
                if (!renameBox.isDir && dot > 0) {
                    editField.select(0, dot);
                } else {
                    editField.selectAll();
                }
            });
        }
    }

    TextInput {
        id: editField
        anchors.fill: parent
        anchors.leftMargin: 5
        anchors.rightMargin: 5
        verticalAlignment: TextInput.AlignVCenter
        horizontalAlignment: renameBox.horizontalAlign
        color: appWin.textPrimary
        selectionColor: appWin.accentColor
        selectedTextColor: "#FFFFFF"
        font.family: "Inter"
        font.pixelSize: 12
        clip: true
        selectByMouse: true

        Keys.onReturnPressed: function(e) {
            e.accepted = true;
            renameBox.commitOrCancel(true);
        }
        Keys.onEnterPressed: function(e) {
            e.accepted = true;
            renameBox.commitOrCancel(true);
        }
        Keys.onEscapePressed: function(e) {
            e.accepted = true;
            renameBox.commitOrCancel(false);
        }
        onActiveFocusChanged: {
            if (!activeFocus && renameBox.visible && !renameBox.cancelled) {
                renameBox.commitOrCancel(true);
            }
        }
    }
}
