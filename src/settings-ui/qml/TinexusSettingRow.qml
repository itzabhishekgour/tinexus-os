// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    Layout.fillWidth: true
    implicitHeight: Math.round((subtitle.length > 0 ? 42 : 38) * Math.max(1.0, Theme.fontScale))
    height: implicitHeight

    property string title: ""
    property string subtitle: ""
    property string iconText: ""
    property string iconId: ""
    property color iconColor: acc.primary
    property bool showIcon: iconText.length > 0 || iconId.length > 0
    property bool showSeparator: true
    property int indentSeparator: 16

    default property alias content: controlSlot.data
    property alias controlItem: controlSlot
    readonly property int maxControlWidth: Math.max(120, Math.round((root.width - 44) * 0.48))

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 12

        // Optional Icon (lazy-loaded only when a caller sets iconId/iconText)
        Loader {
            active: root.showIcon
            visible: root.showIcon
            Layout.preferredWidth: root.showIcon ? 20 : 0
            Layout.preferredHeight: root.showIcon ? 20 : 0
            sourceComponent: TinexusSquircleIcon {
                iconSize: 20
                glyphSize: 11
                iconColor: root.iconColor
                iconId: root.iconId
                iconText: root.iconText
            }
        }

        // Title and Subtitle
        ColumnLayout {
            spacing: 2
            Layout.fillWidth: true
            Layout.minimumWidth: 120
            Layout.alignment: Qt.AlignVCenter

            Text {
                text: root.title
                color: root.pal.textPrimary
                font.pixelSize: Theme.sp(13)
                font.weight: Font.Medium
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Text {
                visible: root.subtitle.length > 0
                text: root.subtitle
                color: root.pal.textSecondary
                font.pixelSize: Theme.sp(11)
                font.weight: Font.Normal
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        // Right control slot
        Item {
            id: controlSlot
            implicitWidth: Math.min(childrenRect.width, root.maxControlWidth)
            implicitHeight: childrenRect.height
            Layout.preferredWidth: Math.max(implicitWidth, 1)
            Layout.preferredHeight: Math.max(implicitHeight, 1)
            Layout.maximumWidth: root.maxControlWidth
            Layout.alignment: Qt.AlignVCenter
        }
    }

    // Hairline Separator Line between rows
    Rectangle {
        anchors.left: parent.left
        anchors.leftMargin: root.showIcon ? 48 : root.indentSeparator
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: root.pal.borderSubtle
        visible: root.showSeparator
    }
}
