// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: root
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)

    Layout.fillWidth: true
    radius: 12
    color: root.pal.bgCard
    border.color: root.pal.borderHairline
    border.width: 1

    default property alias content: innerContainer.data
    property alias contentItem: innerContainer
    property alias margins: innerContainer.anchors.margins
    property alias topMargin: innerContainer.anchors.topMargin
    property alias bottomMargin: innerContainer.anchors.bottomMargin
    property alias leftMargin: innerContainer.anchors.leftMargin
    property alias rightMargin: innerContainer.anchors.rightMargin

    implicitHeight: innerContainer.implicitHeight + innerContainer.anchors.topMargin + innerContainer.anchors.bottomMargin

    // Subtle 1px top inner specular highlight
    Rectangle {
        anchors.top: parent.top
        anchors.topMargin: 1
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        height: 1
        color: root.pal.borderSubtle
    }

    Item {
        id: innerContainer
        anchors.fill: parent
        anchors.margins: 0
    }
}
