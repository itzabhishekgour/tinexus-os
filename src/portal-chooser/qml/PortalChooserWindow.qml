// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: win
    visible: false
    width: 860
    height: 560
    minimumWidth: 620
    minimumHeight: 400
    color: "transparent"

    property var ownerWindow: null
    property var fcBridge: (typeof chooserBridge !== "undefined") ? chooserBridge : null
    property bool modalEnabled: true
    property bool portalMode: false
    property string parentWindowHandle: ""
    property bool isDark: fcBridge ? fcBridge.darkMode : true
    property int accentIndex: fcBridge ? fcBridge.accentIndex : 0

    readonly property var pal: Theme.palette(isDark)

    transientParent: ownerWindow
    modality: modalEnabled ? Qt.WindowModal : Qt.NonModal
    flags: Qt.Dialog | Qt.FramelessWindowHint | (portalMode && modalEnabled ? Qt.WindowStaysOnTopHint : 0)
    title: fcBridge ? fcBridge.title : "Open File"

    onVisibleChanged: {
        if (visible && ownerWindow) {
            win.x = ownerWindow.x + Math.round((ownerWindow.width - win.width) / 2)
            win.y = ownerWindow.y + Math.round((ownerWindow.height - win.height) / 2)
        }
        if (visible) {
            win.raise()
            win.requestActivate()
        }
    }

    onClosing: function(close) {
        if (win.fcBridge) {
            win.fcBridge.cancel()
        }
        close.accepted = false
    }

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: false
        fillColor: win.pal.bgCanvas
        borderColor: win.pal.borderHairline
        borderWidth: 1

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Title bar: drag + close button ONLY (no minimize, maximize, or double-click maximize)
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: win.pal.ssdTitleBg

                MouseArea {
                    anchors.fill: parent
                    onPressed: win.startSystemMove()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 40
                        textFormat: Text.PlainText
                        text: win.fcBridge ? win.fcBridge.title : "Open File"
                        color: win.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    WindowControls {
                        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        targetWindow: win
                        showMinimize: false
                        showMaximize: false
                        isDark: win.isDark
                        accentIndex: win.accentIndex
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: win.pal.borderHairline }

            TinexusFileChooser {
                Layout.fillWidth: true
                Layout.fillHeight: true
                fcBridge: win.fcBridge
                isDark: win.isDark
                accentIndex: win.accentIndex
            }
        }

        WindowResizeEdges {
            targetWindow: win
            edgeSize: 5
        }
    }
}
