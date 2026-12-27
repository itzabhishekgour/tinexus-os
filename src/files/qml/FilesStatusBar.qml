// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesStatusBar.qml — Bottom Status Bar (item count, selection, free space)
// ============================================================================
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: statusRoot
    required property var appWin

    Layout.fillWidth: true
    Layout.preferredHeight: 26
    height: 26
    color: appWin.sidebarBg

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: appWin.borderSubtle
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 12

        Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: {
                if (typeof bridge === "undefined") return "";
                if (bridge.isThisComputer) {
                    var d = bridge.systemDrives.length;
                    return d + (d === 1 ? " storage device" : " storage devices");
                }
                if (bridge.isSpecialPage) return "";
                var total = bridge.itemCount;
                var sel = bridge.selectedCount;
                var base = total + (total === 1 ? " item" : " items");
                return sel > 0 ? (base + "  •  " + sel + " selected") : base;
            }
            color: appWin.textPrimary
            opacity: 0.72
            font.family: "Inter"
            font.pixelSize: 11
        }

        Text {
            text: typeof bridge !== "undefined" ? bridge.freeSpaceStr : ""
            color: appWin.textPrimary
            opacity: 0.72
            font.family: "Inter"
            font.pixelSize: 11
            elide: Text.ElideRight
            visible: text.length > 0
        }
    }
}
