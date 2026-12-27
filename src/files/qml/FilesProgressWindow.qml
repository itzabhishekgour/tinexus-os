// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesProgressWindow.qml — Floating Multi-Operation Transfer Progress Window
// Follows Theme.qml; appears only for paste/DnD/extract/compress > ~500 ms.
// Supports stacked rows, collapsible details, indeterminate archive bars,
// smooth animated progress, and real per-operation Stop button.
// ============================================================================
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: progWin
    required property var appWin

    readonly property var ops: (typeof bridge !== "undefined" && bridge && bridge.activeOperations)
                               ? bridge.activeOperations : []
    readonly property bool hasOps: ops.length > 0
    // Per-operation expanded state map keyed by op id string (collapsed by default)
    property var expandedIds: ({})

    width: 380
    height: Math.max(92, Math.min(460, bodyCol.implicitHeight + 28))
    minimumWidth: 340
    maximumWidth: 460
    minimumHeight: 80
    title: "File Operations"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visible: hasOps

    onVisibleChanged: {
        if (visible && appWin && appWin.visible) {
            progWin.x = appWin.x + Math.max(16, appWin.width - progWin.width - 20);
            progWin.y = appWin.y + Math.max(24, appWin.height - progWin.height - 40);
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

        ColumnLayout {
            id: bodyCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 14
            spacing: 10
            z: 2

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

                    // Header row: title + Stop button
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

                        Rectangle {
                            id: stopBtn
                            objectName: "progressStopBtn_" + opRow.opId
                            Layout.preferredWidth: 52
                            Layout.preferredHeight: 22
                            radius: 6
                            color: stopMouse.pressed
                                   ? Qt.darker(progWin.appWin.errorColor, 1.15)
                                   : (stopMouse.containsMouse ? progWin.appWin.errorColor : progWin.appWin.hoverBg)
                            border.color: stopMouse.containsMouse ? progWin.appWin.errorColor : progWin.appWin.borderSubtle
                            border.width: 1

                            Accessible.role: Accessible.Button
                            Accessible.name: "Stop " + (opRow.modelData.title || "operation")

                            Text {
                                anchors.centerIn: parent
                                text: "Stop"
                                color: stopMouse.containsMouse ? "#FFFFFF" : progWin.appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: stopMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && bridge) {
                                        bridge.cancelOperation(opRow.opId);
                                    }
                                }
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
                            width: Math.max(48, parent.width * 0.30)
                            height: parent.height
                            radius: 3
                            color: progWin.appWin.accentColor

                            SequentialAnimation on x {
                                running: progWin.visible && opRow.isIndet
                                loops: Animation.Infinite
                                NumberAnimation {
                                    from: -indetBar.width
                                    to: track.width
                                    duration: 1150
                                    easing.type: Easing.InOutQuad
                                }
                            }
                        }
                    }

                    // Compact summary line: size + time remaining (no fake % for indeterminate)
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: opRow.isIndet
                                  ? ((opRow.modelData.kind === "extract" ? "Extracting archive • " : "Compressing archive • ")
                                     + progWin.formatElapsed(opRow.modelData.elapsedSec))
                                  : (opRow.modelData.sizeSummary || "Preparing...")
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
}
