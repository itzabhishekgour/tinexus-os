import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    property string text: ""
    property bool primary: false
    property bool destructive: false
    property bool enabled: true
    signal clicked()

    implicitWidth: Math.max(72, btnLabel.implicitWidth + 24)
    implicitHeight: 28
    radius: 6

    opacity: root.enabled ? 1.0 : 0.5
    scale: (root.enabled && btnArea.pressed) ? 0.96 : 1.0
    Behavior on scale {
        NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
    }

    readonly property color accentBase: (typeof bridge !== "undefined" && bridge && bridge.accentColor) ? bridge.accentColor : "#0A84FF"
    color: {
        if (!root.enabled) return "#2c2c2e"
        if (btnArea.pressed) {
            return root.destructive ? "#b8241c" : (root.primary ? Qt.darker(accentBase, 1.25) : "#242426")
        }
        if (btnArea.containsMouse) {
            return root.destructive ? "#e63327" : (root.primary ? Qt.lighter(accentBase, 1.15) : "#444448")
        }
        return root.destructive ? "#ff3b30" : (root.primary ? accentBase : "#343438")
    }

    border.color: {
        if (root.primary) return Qt.darker(accentBase, 1.1)
        if (root.destructive) return "#cc291f"
        return "#1fffffff"
    }
    border.width: 1

    Behavior on color {
        ColorAnimation { duration: 100 }
    }

    Text {
        id: btnLabel
        anchors.centerIn: parent
        text: root.text
        color: root.enabled ? "#ffffff" : "#86868b"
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
