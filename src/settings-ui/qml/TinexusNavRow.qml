// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property bool reduceMotion: (typeof bridge !== "undefined" && bridge.reducedMotion === true)

    property string title: ""
    property string subtitle: ""
    property string valueText: ""
    property string iconName: ""
    property string iconText: ""
    property string iconId: ""
    property color iconColor: acc.primary
    property bool showIcon: iconName.length > 0 || iconText.length > 0 || iconId.length > 0
    property bool showSeparator: true
    property bool showChevron: true
    property bool isFirst: false
    property bool isLast: false
    property int indentSeparator: 16
    property int cardRadius: 11
    property color valueDotColor: "transparent"
    property bool showValueDot: false
    property string badgeText: ""
    property color badgeColor: pal.error
    property bool forceHovered: false

    default property alias trailing: trailingSlot.data

    signal clicked()

    Layout.fillWidth: true
    implicitHeight: Math.round((subtitle.length > 0 ? 52 : 44) * Math.max(1.0, Theme.fontScale))
    height: implicitHeight
    activeFocusOnTab: root.enabled
    Accessible.role: Accessible.Button
    Accessible.name: root.valueText.length > 0
                     ? qsTr("%1, %2").arg(root.title).arg(root.valueText)
                     : root.title

    function activate() {
        if (root.enabled) root.clicked()
    }

    Keys.onReturnPressed: (event) => { root.activate(); event.accepted = true }
    Keys.onEnterPressed: (event) => { root.activate(); event.accepted = true }
    Keys.onSpacePressed: (event) => { root.activate(); event.accepted = true }
    Keys.onRightPressed: (event) => { root.activate(); event.accepted = true }

    opacity: root.enabled ? 1.0 : 0.52

    // Concentric full-row hover / press background matching TinexusCard's 12px outer radius (1px border)
    Rectangle {
        id: rowBg
        anchors.fill: parent
        anchors.leftMargin: 1
        anchors.rightMargin: 1
        anchors.topMargin: root.isFirst ? 1 : 0
        anchors.bottomMargin: root.isLast ? 1 : 0
        topLeftRadius: root.isFirst ? root.cardRadius : 0
        topRightRadius: root.isFirst ? root.cardRadius : 0
        bottomLeftRadius: root.isLast ? root.cardRadius : 0
        bottomRightRadius: root.isLast ? root.cardRadius : 0
        color: !root.enabled
               ? "transparent"
               : (rowArea.pressed
                  ? root.pal.pressedFill
                  : ((rowArea.containsMouse || root.forceHovered) ? root.pal.hoverFill : "transparent"))
        border.color: root.activeFocus ? root.acc.focus_ring : "transparent"
        border.width: root.activeFocus ? 2 : 0

        Behavior on color {
            enabled: !root.reduceMotion
            ColorAnimation { duration: 110; easing.type: Easing.OutCubic }
        }
    }

    MouseArea {
        id: rowArea
        anchors.fill: parent
        hoverEnabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.activate()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 14
        spacing: 12

        // Optional symbolic icon or squircle icon
        Loader {
            active: root.showIcon
            visible: root.showIcon
            Layout.preferredWidth: root.showIcon ? (root.iconName.length > 0 ? 28 : 24) : 0
            Layout.preferredHeight: root.showIcon ? (root.iconName.length > 0 ? 28 : 24) : 0
            Layout.alignment: Qt.AlignVCenter
            sourceComponent: root.iconName.length > 0 ? symbolicIconComp : squircleIconComp
        }

        Component {
            id: symbolicIconComp
            Rectangle {
                radius: 7
                color: Qt.rgba(root.iconColor.r, root.iconColor.g, root.iconColor.b, root.isDark ? 0.16 : 0.12)
                border.color: Qt.rgba(root.iconColor.r, root.iconColor.g, root.iconColor.b, root.isDark ? 0.28 : 0.22)
                border.width: 1

                Image {
                    anchors.centerIn: parent
                    width: 15
                    height: 15
                    sourceSize: Qt.size(30, 30)
                    fillMode: Image.PreserveAspectFit
                    source: "image://tinexus/" + root.iconName + "?color=" + encodeURIComponent(root.iconColor)
                    Accessible.ignored: true
                }
            }
        }

        Component {
            id: squircleIconComp
            TinexusSquircleIcon {
                iconSize: 24
                glyphSize: 12
                iconColor: root.iconColor
                iconId: root.iconId
                iconText: root.iconText
            }
        }

        // Title and optional single-line subtitle
        ColumnLayout {
            spacing: 2
            Layout.fillWidth: true
            Layout.minimumWidth: 110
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

        // Optional trailing custom preview/controls (e.g. mini thumbnail)
        Item {
            id: trailingSlot
            visible: childrenRect.width > 0
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
            Layout.preferredWidth: childrenRect.width
            Layout.preferredHeight: childrenRect.height
            Layout.alignment: Qt.AlignVCenter
        }

        // Optional colored dot indicator (e.g. current accent color)
        Rectangle {
            visible: root.showValueDot
            Layout.preferredWidth: 10
            Layout.preferredHeight: 10
            radius: 5
            color: root.valueDotColor
            border.color: root.pal.borderHairline
            border.width: 1
            Layout.alignment: Qt.AlignVCenter
            Accessible.ignored: true
        }

        // Optional count/status badge
        Rectangle {
            visible: root.badgeText.length > 0
            Layout.preferredHeight: 19
            Layout.preferredWidth: Math.max(19, badgeLbl.implicitWidth + 10)
            radius: 9.5
            color: root.badgeColor
            Layout.alignment: Qt.AlignVCenter

            Text {
                id: badgeLbl
                anchors.centerIn: parent
                text: root.badgeText
                color: "#FFFFFF"
                font.pixelSize: Theme.sp(10)
                font.weight: Font.DemiBold
            }
        }

        // Optional summary value text on right
        Text {
            visible: root.valueText.length > 0
            text: root.valueText
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            elide: Text.ElideRight
            Layout.maximumWidth: Math.max(100, Math.round(root.width * 0.40))
            Layout.alignment: Qt.AlignVCenter
            horizontalAlignment: Text.AlignRight
        }

        // Trailing drill-down chevron
        Image {
            visible: root.showChevron
            Layout.preferredWidth: 12
            Layout.preferredHeight: 12
            sourceSize: Qt.size(24, 24)
            source: "image://tinexus/go-next-symbolic?color=" + encodeURIComponent(
                        (rowArea.containsMouse || root.forceHovered) ? root.pal.textPrimary : root.pal.textSecondary)
            fillMode: Image.PreserveAspectFit
            opacity: (rowArea.containsMouse || root.forceHovered) ? 0.92 : 0.62
            Layout.alignment: Qt.AlignVCenter
            Accessible.ignored: true

            transform: Translate {
                x: (rowArea.containsMouse || root.forceHovered) && !root.reduceMotion ? 2 : 0
                Behavior on x {
                    enabled: !root.reduceMotion
                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                }
            }
        }
    }

    // Hairline separator between grouped rows
    Rectangle {
        anchors.left: parent.left
        anchors.leftMargin: root.showIcon ? (root.iconName.length > 0 ? 56 : 52) : root.indentSeparator
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: root.pal.borderSubtle
        visible: root.showSeparator
    }
}
