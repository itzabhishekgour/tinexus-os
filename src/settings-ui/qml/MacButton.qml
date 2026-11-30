import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: root
    property string text: ""
    property bool primary: false
    property bool destructive: false
    property bool enabled: true
    signal clicked()

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    implicitWidth: Math.max(72, btnLabel.implicitWidth + 24)
    implicitHeight: 28
    radius: 6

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
        if (root.primary) return root.acc.primary
        if (root.destructive) return root.pal.error
        return root.pal.borderHairline
    }
    border.width: 1

    Behavior on color {
        ColorAnimation { duration: 100 }
    }

    Text {
        id: btnLabel
        anchors.centerIn: parent
        text: root.text
        color: {
            if (!root.enabled) return root.pal.textDisabled
            if (root.destructive) return "#ffffff"
            if (root.primary) return root.acc.btn_text
            return root.pal.textPrimary
        }
        font.pixelSize: 12
        font.weight: Font.Medium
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
