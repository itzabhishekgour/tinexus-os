// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ApplicationWindow {
    id: win
    visible: false
    width: 860
    height: 560
    minimumWidth: 620
    minimumHeight: 400
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge.title : "Open File"

    readonly property bool isDark: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge.darkMode : true
    readonly property int accentIndex: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge.accentIndex : 0
    readonly property var pal: Theme.palette(isDark)

    onClosing: function(close) {
        if (typeof chooserBridge !== "undefined" && chooserBridge) {
            chooserBridge.cancel()
        }
        close.accepted = false
    }

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: win.visibility === Window.Maximized || win.visibility === Window.FullScreen
        fillColor: win.pal.bgCanvas
        borderColor: win.pal.borderHairline
        borderWidth: isSharp ? 0 : 1

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Title bar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                color: win.pal.ssdTitleBg

                MouseArea {
                    anchors.fill: parent
                    onPressed: win.startSystemMove()
                    onDoubleClicked: {
                        if (win.visibility === Window.Maximized) win.showNormal()
                        else win.showMaximized()
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge.title : "Open File"
                        color: win.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    WindowControls {
                        targetWindow: win
                        showMinimize: false
                        showMaximize: true
                        isDark: win.isDark
                        accentIndex: win.accentIndex
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: win.pal.borderHairline }

            TinexusFileChooser {
                Layout.fillWidth: true
                Layout.fillHeight: true
                fcBridge: (typeof chooserBridge !== "undefined") ? chooserBridge : null
                isDark: win.isDark
                accentIndex: win.accentIndex
            }
        }

        WindowResizeEdges {
            targetWindow: win
        }
    }
}
