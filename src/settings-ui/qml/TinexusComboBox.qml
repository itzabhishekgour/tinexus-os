// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import "../../common/qml"

ComboBox {
    id: root
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    TextMetrics {
        id: labelMetrics
        font.pixelSize: 12
        font.weight: Font.Medium
        text: root.displayText
    }

    implicitWidth: Math.min(210, Math.max(150, Math.round(labelMetrics.width + 42)))
    implicitHeight: 28

    delegate: ItemDelegate {
        width: ListView.view ? ListView.view.width : root.width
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
                anchors.verticalCenter: parent.verticalCenter
            }

            Text {
                text: modelData
                width: Math.max(60, parent.width - 22)
                color: highlighted ? root.acc.btn_text : root.pal.textPrimary
                font.pixelSize: 12
                font.weight: (root.currentIndex === index && !highlighted) ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        background: Rectangle {
            color: highlighted
                   ? root.acc.primary
                   : (hovered
                      ? root.pal.hoverFill
                      : (root.currentIndex === index ? root.acc.selected_tint : "transparent"))
            radius: 5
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
        rightPadding: root.indicator.width + 14
        text: root.displayText
        font.pixelSize: 12
        font.weight: Font.Medium
        color: root.pal.textPrimary
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        clip: true
    }

    background: Rectangle {
        implicitWidth: 150
        implicitHeight: 28
        color: root.down ? root.pal.pressedFill : (root.hovered ? root.pal.hoverFill : root.pal.inputBg)
        border.color: root.visualFocus ? root.acc.focus_ring : root.pal.borderHairline
        border.width: root.visualFocus ? 2 : 1
        radius: 6

        Behavior on color {
            ColorAnimation { duration: 80 }
        }
    }

    popup: Popup {
        x: Math.round(root.width - width)
        y: root.height + 4
        width: Math.max(root.width, 254)
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 220)
        padding: 4

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            boundsBehavior: Flickable.StopAtBounds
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
