// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesProgressWindow.qml — Floating Multi-Operation Transfer Progress Window
// Follows Theme.qml; appears only for paste/DnD/extract/compress > ~500 ms.
// Window controls: Minimize (to RestInTray) and Close only (no Stop button).
// Close (X) or Escape asks before stopping, using the right action verb.
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Window {
    id: progWin
    required property var appWin

    readonly property var ops: (typeof bridge !== "undefined" && bridge && bridge.activeOperations)
                               ? bridge.activeOperations : []
    readonly property bool hasOps: ops.length > 0
    // Per-operation expanded state map keyed by op id string (collapsed by default)
    property var expandedIds: ({})
    // 0 = no confirm open, -1 = confirm stop all, > 0 = confirm stop single op id
    property int confirmTargetOpId: 0
    readonly property bool confirmOpen: confirmTargetOpId !== 0
    property bool allowCloseNow: false
    property int elapsedTick: 0

    Timer {
        interval: 1000
        repeat: true
        running: progWin.visible && progWin.hasOps
        onTriggered: progWin.elapsedTick++
    }

    readonly property var confirmOp: {
        if (confirmTargetOpId <= 0) return null;
        for (var i = 0; i < ops.length; ++i) {
            if ((ops[i].id || 0) === confirmTargetOpId) return ops[i];
        }
        return null;
    }

    function verbIng(kind) {
        if (kind === "move") return "moving";
        if (kind === "extract") return "extracting";
        if (kind === "compress") return "compressing";
        return "copying";
    }

    function verbCap(kind) {
        if (kind === "move") return "Moving";
        if (kind === "extract") return "Extracting";
        if (kind === "compress") return "Compressing";
        return "Copying";
    }

    readonly property string confirmTitle: {
        if (confirmTargetOpId === -1) {
            if (ops.length === 1) return "Stop " + verbIng(ops[0].kind) + "?";
            return "Stop all " + ops.length + " operations?";
        }
        if (confirmOp) return "Stop " + verbIng(confirmOp.kind) + "?";
        return "Stop operation?";
    }

    readonly property string confirmBody: {
        if (confirmTargetOpId === -1 && ops.length > 1) {
            return "All running operations will be stopped. Files that existed before will not be deleted.";
        }
        return "Progress so far will be discarded. Files that existed before will not be deleted.";
    }

    readonly property string confirmKeepLabel: {
        if (confirmTargetOpId === -1) {
            if (ops.length === 1) return "Keep " + verbCap(ops[0].kind);
            return "Keep Running";
        }
        if (confirmOp) return "Keep " + verbCap(confirmOp.kind);
        return "Keep Running";
    }

    readonly property string confirmStopLabel: {
        if (confirmTargetOpId === -1 && ops.length > 1) return "Stop All";
        return "Stop";
    }

    function requestStopConfirmation(opId) {
        if (!hasOps) return;
        if (opId === -1 && ops.length === 1) {
            confirmTargetOpId = ops[0].id || 0;
        } else {
            confirmTargetOpId = opId;
        }
        keepBtn.forceActiveFocus();
    }

    function confirmStopAction() {
        var tgt = confirmTargetOpId;
        confirmTargetOpId = 0;
        if (typeof bridge === "undefined" || !bridge) return;
        if (tgt === -1) {
            bridge.cancelAllOperations();
        } else if (tgt > 0) {
            bridge.cancelOperation(tgt);
        }
    }

    function dismissConfirmation() {
        confirmTargetOpId = 0;
    }

    width: 392
    height: Math.max(confirmOpen ? 186 : 116, Math.min(480, bodyCol.implicitHeight + 60))
    minimumWidth: 340
    maximumWidth: 460
    minimumHeight: 112
    title: "File Operations"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visible: hasOps

    onOpsChanged: {
        // Auto-close the warning if the target operation finishes while the warning is open.
        if (confirmTargetOpId === -1 && ops.length === 0) {
            confirmTargetOpId = 0;
        } else if (confirmTargetOpId > 0) {
            var found = false;
            for (var i = 0; i < ops.length; ++i) {
                if ((ops[i].id || 0) === confirmTargetOpId) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                confirmTargetOpId = 0;
            }
        }
    }

    onVisibleChanged: {
        if (visible && appWin && appWin.visible) {
            progWin.x = appWin.x + Math.max(16, appWin.width - progWin.width - 20);
            progWin.y = appWin.y + Math.max(24, appWin.height - progWin.height - 40);
        }
        if (!visible) {
            confirmTargetOpId = 0;
        }
    }

    onClosing: function(close) {
        if (!allowCloseNow && hasOps) {
            close.accepted = false;
            requestStopConfirmation(-1);
        }
    }

    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        onActivated: {
            if (progWin.confirmOpen) {
                progWin.dismissConfirmation();
            } else if (progWin.hasOps) {
                progWin.requestStopConfirmation(-1);
            }
        }
    }

    function isExpanded(opId) {
        return Boolean(expandedIds[String(opId)]);
    }

    function toggleExpanded(opId) {
        var next = ({});
        for (var k in expandedIds) {
            next[k] = expandedIds[k];
        }
        var key = String(opId);
        next[key] = !Boolean(next[key]);
        expandedIds = next;
    }

    function formatElapsed(sec) {
        var s = Math.max(0, Math.floor(sec || 0));
        if (s < 60) return s + "s elapsed";
        var m = Math.floor(s / 60);
        var rem = s % 60;
        return m + "m " + rem + "s elapsed";
    }

    RoundedWindowFrame {
        id: frameRect
        cornerRadius: 12
        isSharp: false
        fillColor: progWin.appWin.modalBg
        borderColor: progWin.appWin.borderSubtle
        borderWidth: 1

        MouseArea {
            anchors.fill: parent
            z: 0
            onPressed: progWin.startSystemMove()
        }

        // Top Titlebar: label + Minimize / Close only (no maximize, no Stop button)
        RowLayout {
            id: titleBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            anchors.topMargin: 10
            height: 24
            z: 3

            Text {
                Layout.fillWidth: true
                text: progWin.ops.length > 1
                      ? ("File Operations (" + progWin.ops.length + ")")
                      : "File Operations"
                color: progWin.appWin.textSecondary
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }

            WindowControls {
                id: winControls
                targetWindow: progWin
                showMaximize: false
                showMinimize: true
                isDark: progWin.appWin.isDark
                accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            }
        }

        Rectangle {
            id: titleDivider
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: titleBar.bottom
            anchors.topMargin: 6
            height: 1
            color: progWin.appWin.borderSubtle
            z: 2
        }

        ScrollView {
            id: bodyScroll
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: titleDivider.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            anchors.topMargin: 10
            anchors.bottomMargin: 10
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            contentWidth: availableWidth
            z: 2

            ColumnLayout {
                id: bodyCol
                width: bodyScroll.availableWidth
                spacing: 10

            Repeater {
                id: opsRepeater
                model: progWin.ops

                delegate: ColumnLayout {
                    id: opRow
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 6

                    readonly property int opId: modelData.id || 0
                    readonly property bool isIndet: Boolean(modelData.indeterminate)
                    readonly property real opProg: isIndet ? 0.0 : Math.max(0.0, Math.min(1.0, modelData.progress || 0.0))
                    readonly property bool expanded: progWin.isExpanded(opId)

                    // Separator between stacked operations
                    Rectangle {
                        visible: opRow.index > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        Layout.bottomMargin: 4
                        color: progWin.appWin.borderSubtle
                    }

                    // Header row: title + per-row small ✕ (only when 2+ ops are active)
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: opRow.modelData.title || "Working..."
                            color: progWin.appWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            elide: Text.ElideMiddle
                        }

                        Item {
                            id: rowCloseBtn
                            objectName: "progressRowCloseBtn_" + opRow.opId
                            visible: progWin.ops.length > 1
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20

                            Rectangle {
                                anchors.fill: parent
                                radius: 10
                                color: rowCloseMouse.pressed
                                       ? Qt.rgba(progWin.appWin.errorColor.r, progWin.appWin.errorColor.g, progWin.appWin.errorColor.b, 0.28)
                                       : (rowCloseMouse.containsMouse
                                              ? Qt.rgba(progWin.appWin.errorColor.r, progWin.appWin.errorColor.g, progWin.appWin.errorColor.b, 0.16)
                                              : "transparent")
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "✕"
                                color: rowCloseMouse.containsMouse ? progWin.appWin.errorColor : progWin.appWin.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }

                            Accessible.role: Accessible.Button
                            Accessible.name: "Stop " + (opRow.modelData.title || "operation")

                            MouseArea {
                                id: rowCloseMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: progWin.requestStopConfirmation(opRow.opId)
                            }
                        }
                    }

                    // Smooth progress bar (indeterminate pulse for archive tools)
                    Rectangle {
                        id: track
                        Layout.fillWidth: true
                        Layout.preferredHeight: 6
                        radius: 3
                        color: progWin.appWin.isDark ? Qt.rgba(1, 1, 1, 0.11) : Qt.rgba(0, 0, 0, 0.09)
                        clip: true

                        Rectangle {
                            visible: !opRow.isIndet
                            height: parent.height
                            radius: 3
                            color: progWin.appWin.accentColor
                            width: parent.width * opRow.opProg
                            Behavior on width {
                                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                            }
                        }

                        Rectangle {
                            id: indetBar
                            visible: opRow.isIndet
                            property real normPos: 0.0
                            width: Math.max(48, parent.width * 0.30)
                            height: parent.height
                            x: -width + (parent.width + width) * normPos
                            radius: 3
                            color: progWin.appWin.accentColor

                            NumberAnimation on normPos {
                                running: progWin.visible && opRow.isIndet
                                loops: Animation.Infinite
                                from: 0.0
                                to: 1.0
                                duration: 1150
                                easing.type: Easing.InOutQuad
                            }
                        }
                    }

                    // Compact summary line: size + time remaining (no fake % for indeterminate)
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: {
                                const _t = progWin.elapsedTick;
                                return opRow.isIndet
                                    ? ((opRow.modelData.kind === "extract" ? "Extracting archive • " : "Compressing archive • ")
                                       + progWin.formatElapsed(opRow.modelData.elapsedSec))
                                    : (opRow.modelData.sizeSummary || "Preparing...");
                            }
                            color: progWin.appWin.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }

                        Text {
                            visible: !opRow.isIndet && Boolean(opRow.modelData.etaStr)
                            text: opRow.modelData.etaStr || ""
                            color: progWin.appWin.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                        }
                    }

                    // Collapsible "Show details" toggle (collapsed by default)
                    Text {
                        id: detailsToggle
                        objectName: "progressDetailsToggle_" + opRow.opId
                        text: opRow.expanded ? "Hide details ▴" : "Show details ▾"
                        color: toggleMouse.containsMouse ? progWin.appWin.accentColor : progWin.appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Medium

                        MouseArea {
                            id: toggleMouse
                            anchors.fill: parent
                            anchors.margins: -4
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: progWin.toggleExpanded(opRow.opId)
                        }
                    }

                    // Details section (current file, speed, items remaining)
                    Rectangle {
                        visible: opRow.expanded
                        Layout.fillWidth: true
                        implicitHeight: detailsCol.implicitHeight + 14
                        radius: 8
                        color: progWin.appWin.isDark ? Qt.rgba(1, 1, 1, 0.045) : Qt.rgba(0, 0, 0, 0.04)
                        border.color: progWin.appWin.borderSubtle
                        border.width: 1

                        ColumnLayout {
                            id: detailsCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 8
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Text {
                                    text: "File:"
                                    color: progWin.appWin.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: opRow.modelData.currentFile || "—"
                                    color: progWin.appWin.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                visible: !opRow.isIndet

                                Text {
                                    text: opRow.modelData.speedStr ? ("Speed: " + opRow.modelData.speedStr) : "Speed: —"
                                    color: progWin.appWin.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                }

                                Item { Layout.fillWidth: true }

                                Text {
                                    readonly property int rem: opRow.modelData.itemsRemaining || 0
                                    text: rem === 1 ? "1 item remaining" : (rem + " items remaining")
                                    color: progWin.appWin.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }
            }
            }
        }

        // Confirmation overlay when Close (X), per-row ✕, or Escape is pressed
        Rectangle {
            id: confirmScrim
            objectName: "progressConfirmOverlay"
            anchors.fill: parent
            radius: 12
            z: 20
            visible: progWin.confirmOpen
            color: progWin.appWin.isDark ? Qt.rgba(0, 0, 0, 0.58) : Qt.rgba(0, 0, 0, 0.34)

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
            }

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 24, 344)
                height: confirmCol.implicitHeight + 32
                radius: 11
                color: progWin.appWin.modalBg
                border.color: progWin.appWin.borderSubtle
                border.width: 1

                ColumnLayout {
                    id: confirmCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 16
                    spacing: 8

                    Text {
                        id: confirmTitleText
                        objectName: "progressConfirmTitle"
                        Layout.fillWidth: true
                        text: progWin.confirmTitle
                        color: progWin.appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 14
                        font.weight: Font.Bold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: progWin.confirmBody
                        color: progWin.appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                        lineHeight: 1.3
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        spacing: 8

                        Item { Layout.fillWidth: true }

                        Rectangle {
                            id: stopConfirmBtn
                            objectName: "progressConfirmStopBtn"
                            activeFocusOnTab: true
                            Layout.preferredHeight: 28
                            Layout.preferredWidth: Math.max(68, stopConfirmText.implicitWidth + 24)
                            radius: 7
                            color: stopConfirmMouse.pressed
                                   ? Qt.darker(progWin.appWin.errorColor, 1.15)
                                   : (stopConfirmMouse.containsMouse ? progWin.appWin.errorColor : progWin.appWin.hoverBg)
                            border.color: stopConfirmBtn.activeFocus ? progWin.appWin.accentColor : (stopConfirmMouse.containsMouse ? progWin.appWin.errorColor : progWin.appWin.borderSubtle)
                            border.width: 1
                            Keys.onReturnPressed: progWin.confirmStopAction()
                            Keys.onEnterPressed: progWin.confirmStopAction()
                            Keys.onSpacePressed: progWin.confirmStopAction()

                            Text {
                                id: stopConfirmText
                                anchors.centerIn: parent
                                text: progWin.confirmStopLabel
                                color: stopConfirmMouse.containsMouse ? "#FFFFFF" : progWin.appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: stopConfirmMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: progWin.confirmStopAction()
                            }
                        }

                        Rectangle {
                            id: keepBtn
                            objectName: "progressConfirmKeepBtn"
                            activeFocusOnTab: true
                            Layout.preferredHeight: 28
                            Layout.preferredWidth: Math.max(96, keepConfirmText.implicitWidth + 24)
                            radius: 7
                            color: keepMouse.pressed
                                   ? Qt.darker(progWin.appWin.accentColor, 1.12)
                                   : (keepMouse.containsMouse ? Qt.lighter(progWin.appWin.accentColor, 1.06) : progWin.appWin.accentColor)
                            border.color: keepBtn.activeFocus ? progWin.appWin.textPrimary : "transparent"
                            border.width: keepBtn.activeFocus ? 1 : 0

                            Keys.onReturnPressed: progWin.dismissConfirmation()
                            Keys.onEnterPressed: progWin.dismissConfirmation()
                            Keys.onSpacePressed: progWin.dismissConfirmation()

                            Text {
                                id: keepConfirmText
                                anchors.centerIn: parent
                                text: progWin.confirmKeepLabel
                                color: progWin.appWin.accentBtnText
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                id: keepMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: progWin.dismissConfirmation()
                            }
                        }
                    }
                }
            }
        }
    }
}
