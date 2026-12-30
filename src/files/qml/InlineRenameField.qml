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
    property int fontPixelSize: 12
    property bool allowMultilineWidth: false
    property real minBoxWidth: 0
    property real maxBoxWidth: 260

    readonly property bool isRenaming: !renameBox.pooled &&
                                       renameBox.viewActive &&
                                       typeof bridge !== "undefined" &&
                                       bridge.inlineRenamePath !== "" &&
                                       bridge.inlineRenamePath === renameBox.itemPath
    visible: isRenaming
    width: allowMultilineWidth
           ? Math.max(minBoxWidth, Math.min(maxBoxWidth, editMetrics.advanceWidth + 24))
           : implicitWidth
    z: 25
    radius: 5
    color: appWin.inputBg
    border.color: appWin.accentColor
    border.width: 1.5

    property bool cancelled: false
    property bool pooled: false

    function resetForPool() {
        pooled = true;
        cancelled = true;
        editField.focus = false;
        editField.text = "";
    }

    function restoreAfterReuse() {
        pooled = false;
        cancelled = false;
        if (visible) {
            focusAndSelectName();
        }
    }

    function focusAndSelectName() {
        editField.text = renameBox.itemName;
        Qt.callLater(function() {
            if (!renameBox.visible || renameBox.pooled) return;
            editField.forceActiveFocus();
            const dot = renameBox.itemName.lastIndexOf(".");
            if (!renameBox.isDir && dot > 0) {
                editField.select(0, dot);
            } else {
                editField.selectAll();
            }
        });
    }

    TextMetrics {
        id: editMetrics
        font: editField.font
        text: editField.text
    }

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
        if (visible && !pooled) {
            cancelled = false;
            focusAndSelectName();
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
        font.pixelSize: renameBox.fontPixelSize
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
            if (!activeFocus && renameBox.visible && !renameBox.cancelled && !renameBox.pooled) {
                renameBox.commitOrCancel(true);
            }
        }
    }

    Connections {
        target: renameBox.Window.window
        function onActiveChanged() {
            if (target && !target.active && renameBox.visible && !renameBox.cancelled && !renameBox.pooled) {
                renameBox.commitOrCancel(true);
            }
        }
    }
}
