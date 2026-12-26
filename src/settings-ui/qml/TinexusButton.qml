// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: root
    property string text: ""
    property string iconName: ""
    property bool primary: false
    property bool destructive: false
    signal clicked()

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color fgColor: {
        if (!root.enabled) return root.pal.textDisabled
        if (root.destructive) return "#ffffff"
        if (root.primary) return root.acc.btn_text
        return root.pal.textPrimary
    }

    implicitWidth: Math.max(72, btnContent.implicitWidth + 24)
    implicitHeight: Math.round(28 * Math.max(1.0, Theme.fontScale * 0.92))
    radius: 6
    activeFocusOnTab: root.enabled
    Accessible.role: Accessible.Button
    Accessible.name: root.text

    function activate() {
        if (root.enabled) root.clicked()
    }

    Keys.onReturnPressed: (event) => { root.activate(); event.accepted = true }
    Keys.onEnterPressed: (event) => { root.activate(); event.accepted = true }
    Keys.onSpacePressed: (event) => { root.activate(); event.accepted = true }

    opacity: root.enabled ? 1.0 : 0.5
    scale: (root.enabled && btnArea.pressed) ? 0.96 : 1.0
    Behavior on scale {
        NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
    }

    color: {
        if (!root.enabled) return root.pal.bgSidebar
        if (btnArea.pressed) {
            return root.destructive ? "#b8241c" : (root.primary ? root.acc.pressed : root.pal.pressedFill)
        }
        if (btnArea.containsMouse) {
            return root.destructive ? "#e63327" : (root.primary ? root.acc.hover : root.pal.hoverFill)
        }
        return root.destructive ? root.pal.error : (root.primary ? root.acc.primary : root.pal.bgSidebar)
    }

    border.color: {
        if (root.activeFocus) return root.acc.focus_ring
        if (root.primary) return root.acc.primary
        if (root.destructive) return root.pal.error
        return root.pal.borderHairline
    }
    border.width: root.activeFocus ? 2 : 1

    Behavior on color {
        ColorAnimation { duration: 100 }
    }

    Row {
        id: btnContent
        anchors.centerIn: parent
        spacing: 6

        Image {
            visible: root.iconName.length > 0
            width: 13
            height: 13
            sourceSize: Qt.size(13, 13)
            anchors.verticalCenter: parent.verticalCenter
            fillMode: Image.PreserveAspectFit
            source: root.iconName.length > 0
                    ? ("image://tinexus/" + root.iconName + "?color=" + encodeURIComponent(root.fgColor))
                    : ""
        }

        Text {
            id: btnLabel
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            color: root.fgColor
            font.pixelSize: Theme.sp(12)
            font.weight: Font.Medium
        }
    }

    MouseArea {
        id: btnArea
        anchors.fill: parent
        hoverEnabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: {
            if (root.enabled) {
                root.clicked()
            }
        }
    }
}
