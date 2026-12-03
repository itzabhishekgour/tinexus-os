import QtQuick
import QtQuick.Controls
import "../../common/qml"

ComboBox {
    id: root
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    implicitWidth: Math.max(140, contentItem.implicitWidth + 36)
    implicitHeight: 28

    delegate: ItemDelegate {
        width: root.width
        height: 28
        highlighted: root.highlightedIndex === index

        contentItem: Row {
            spacing: 8
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.right: parent.right
            anchors.rightMargin: 10

            Text {
                text: root.currentIndex === index ? "✓" : " "
                color: highlighted ? root.acc.btn_text : root.acc.primary
                font.pixelSize: 12
                font.bold: true
                width: 14
            }

            Text {
                text: modelData
                color: highlighted ? root.acc.btn_text : root.pal.textPrimary
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }

        background: Rectangle {
            color: highlighted ? root.acc.primary : (hovered ? root.pal.hoverFill : "transparent")
            radius: 4
            anchors.fill: parent
            anchors.margins: 2
        }
    }

    indicator: Text {
        x: root.width - width - 10
        y: root.topPadding + (root.availableHeight - height) / 2
        text: "▾"
        font.pixelSize: 12
        color: root.pal.textSecondary
    }

    contentItem: Text {
        leftPadding: 10
        rightPadding: root.indicator.width + 12
        text: root.displayText
        font.pixelSize: 12
        font.weight: Font.Medium
        color: root.pal.textPrimary
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 28
        color: root.down ? root.pal.pressedFill : (root.hovered ? root.pal.hoverFill : root.pal.bgSidebar)
        border.color: root.pal.borderHairline
        border.width: 1
        radius: 6

        Behavior on color {
            ColorAnimation { duration: 80 }
        }
    }

    popup: Popup {
        y: root.height + 4
        width: root.width
        implicitHeight: contentItem.implicitHeight + 8
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator { }
        }

        background: Rectangle {
            color: root.pal.bgCard
            border.color: root.pal.borderHairline
            border.width: 1
            radius: 8
        }
    }
}
