// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// TinexusToolTip.qml — Theme-Synced ToolTip Component for Tinexus Applications
// ============================================================================
import QtQuick
import QtQuick.Controls.Basic
import "."

ToolTip {
    id: tip

    property bool darkMode: true
    readonly property var pal: Theme.palette(darkMode)

    delay: 400
    timeout: 5000
    padding: 0
    margins: 6

    contentItem: Text {
        text: tip.text
        textFormat: Text.PlainText
        color: tip.pal.textPrimary
        font.family: "Inter"
        font.pixelSize: 11
        font.weight: Font.Medium
        leftPadding: 8
        rightPadding: 8
        topPadding: 5
        bottomPadding: 5
    }

    background: Rectangle {
        radius: 6
        color: tip.pal.bgCard
        border.color: tip.pal.borderHairline
        border.width: 1
    }
}
