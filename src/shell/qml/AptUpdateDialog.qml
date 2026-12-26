// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AptUpdateDialog.qml — Live APT Update Status & Progress Modal
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 120
    readonly property int cardWidth: 440
    readonly property int cardHeight: 288
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    readonly property bool running: typeof bridge !== "undefined" && bridge.aptUpdateRunning
    readonly property bool online: typeof bridge !== "undefined" && bridge.aptUpdateOnline
    readonly property bool succeeded: typeof bridge !== "undefined" && bridge.aptUpdateSuccess
    readonly property string statusText: typeof bridge !== "undefined" ? bridge.aptUpdateStatus : ""
    readonly property string logText: typeof bridge !== "undefined" ? bridge.aptUpdateLog : ""

    Item {
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight
        transform: Translate {
            y: aptGlass.openOffsetY
        }

        JellyFluid {
            id: aptGlass
            anchors.fill: parent
            materialType: "popover"
            jellyStyleV1: true
            useModalOpacity: true
            jellyEnabled: true
            jellyOpen: typeof bridge !== "undefined" && bridge && bridge.aptUpdateOpen
            openEdge: "center"
            elevation: 3
            darkMode: root.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
            cornerRadius: Theme.jelly.radiusPopup
            traceLabel: "AptUpdateDialog"
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.jelly.pad + 5
            spacing: Theme.jelly.spaceSm

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Image {
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    sourceSize: Qt.size(20, 20)
                    fillMode: Image.PreserveAspectFit
                    source: "image://icon/" + (root.running
                            ? "system-software-update-symbolic"
                            : (root.succeeded ? "emblem-ok-symbolic" : "dialog-warning-symbolic")) +
                            "?color=" + encodeURIComponent(root.running ? root.acc.primary : (root.succeeded ? root.pal.success : root.pal.error))
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "APT Package Index Update"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 15
                        font.bold: true
                    }

                    Text {
                        text: root.statusText
                        textFormat: Text.PlainText
                        color: !root.online && !root.running ? root.pal.error : root.pal.glassTextSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            // Indeterminate progress bar while apt-get update executes
            Rectangle {
                Layout.fillWidth: true
                height: 4
                radius: 2
                color: root.pal.borderSubtle
                clip: true

                Rectangle {
                    id: barFill
                    height: parent.height
                    radius: 2
                    width: root.running ? parent.width * 0.35 : (root.succeeded ? parent.width : 0)
                    color: root.running ? root.acc.primary : (root.succeeded ? root.pal.success : root.pal.error)
                    x: 0

                    SequentialAnimation on x {
                        id: barIndetAnim
                        loops: Animation.Infinite
                        running: root.running
                        NumberAnimation {
                            from: -barFill.width
                            to: barFill.parent ? barFill.parent.width : 404
                            duration: 1100
                            easing.type: Easing.InOutQuad
                        }
                        onRunningChanged: {
                            if (!running) barFill.x = 0
                        }
                    }
                }
            }

            // Live terminal output log area
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.jelly.radiusRow
                color: root.pal.glassRowBg
                border.color: root.pal.glassRowBorder
                border.width: 1
                clip: true

                Flickable {
                    id: logFlick
                    anchors.fill: parent
                    anchors.margins: 8
                    contentWidth: width
                    contentHeight: logArea.implicitHeight
                    clip: true

                    onContentHeightChanged: {
                        if (contentHeight > height) {
                            contentY = contentHeight - height
                        }
                    }

                    Text {
                        id: logArea
                        width: logFlick.width
                        text: root.logText.length > 0 ? root.logText : "Waiting for status..."
                        textFormat: Text.PlainText
                        color: root.pal.textPrimary
                        font.family: "JetBrains Mono"
                        font.pixelSize: 11
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 104
                    height: 30
                    radius: 8
                    visible: !root.running
                    color: retryMouse.containsMouse ? root.acc.hover : root.acc.primary

                    Text {
                        anchors.centerIn: parent
                        text: "Run Again"
                        color: root.acc.btn_text
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: retryMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.requestAptUpdate()
                        }
                    }
                }

                Rectangle {
                    width: 100
                    height: 30
                    radius: 8
                    color: closeMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
                    border.color: root.pal.borderHairline
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: root.running ? "Cancel" : "Close"
                        color: root.pal.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.closeAptUpdate()
                        }
                    }
                }
            }
        }
    }
}
