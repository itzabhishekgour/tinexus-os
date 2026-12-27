// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesAboutWindow.qml — Compact Frameless About Box (Close Only, Draggable)
// Matches Tinexus window frame & WindowControls; closes with Escape.
// "What's New" lines are read from the packaged whats-new.json file.
// ============================================================================
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: aboutWin
    required property var appWin

    width: 396
    height: 470
    minimumWidth: 396
    maximumWidth: 396
    minimumHeight: 470
    maximumHeight: 470
    title: "About Files"
    color: "transparent"
    transientParent: appWin
    flags: Qt.Window | Qt.FramelessWindowHint

    readonly property var whatsNewGroups: (typeof bridge !== "undefined" && bridge && bridge.whatsNewEntries) ? bridge.whatsNewEntries : []
    readonly property var whatsNewLines: {
        var lines = [];
        for (var g = 0; g < whatsNewGroups.length; ++g) {
            var grp = whatsNewGroups[g];
            var items = (grp && grp.items) ? grp.items : [];
            for (var i = 0; i < items.length && lines.length < 5; ++i) {
                lines.push(String(items[i]));
            }
            if (lines.length >= 5) break;
        }
        return lines;
    }

    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        onActivated: aboutWin.close()
    }

    function present() {
        if (appWin) {
            aboutWin.x = appWin.x + Math.round((appWin.width - aboutWin.width) / 2);
            aboutWin.y = appWin.y + Math.round((appWin.height - aboutWin.height) / 2);
        }
        aboutWin.show();
        aboutWin.raise();
        aboutWin.requestActivate();
    }

    RoundedWindowFrame {
        id: frameRect
        cornerRadius: 12
        isSharp: false
        fillColor: appWin.modalBg
        borderColor: appWin.borderSubtle
        borderWidth: 1

        // Draggable window surface (same mechanism as other Tinexus frameless windows)
        MouseArea {
            anchors.fill: parent
            z: 0
            onPressed: aboutWin.startSystemMove()
        }

        // Top-right Tinexus window controls: Close only (no maximize or minimize)
        WindowControls {
            id: winControls
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 12
            anchors.rightMargin: 14
            z: 10
            targetWindow: aboutWin
            showMaximize: false
            showMinimize: false
            isDark: appWin.isDark
            accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
        }

        ColumnLayout {
            id: bodyCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.leftMargin: 26
            anchors.rightMargin: 26
            anchors.topMargin: 28
            anchors.bottomMargin: 22
            spacing: 0
            z: 2

            // ── Centred Identity Block ──────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 56
                    Layout.preferredHeight: 56
                    radius: 14
                    color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.14)
                    border.color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.30)
                    border.width: 1

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "folders/folder"
                        tintEnabled: false
                        size: 34
                    }
                }

                Item { Layout.preferredHeight: 2 }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: "Tinexus Files"
                    color: appWin.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 19
                    font.weight: Font.Bold
                }

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: bodyCol.width - 16
                    Layout.preferredWidth: Math.min(bodyCol.width - 16, verText.implicitWidth + 16)
                    Layout.preferredHeight: 20
                    radius: 10
                    color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.16)

                    Text {
                        id: verText
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: typeof bridge !== "undefined" ? ("v" + bridge.appVersion) : "v0.1.0"
                        color: appWin.accentColor
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                    }
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: "Simple, safe file manager for Tinexus OS."
                    color: appWin.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: "© 2026 Tinexus Contributors  •  GPL-2.0-or-later"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 11
                }
            }

            // ── Divider ─────────────────────────────────────────────
            Item { Layout.preferredHeight: 16 }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: appWin.borderSubtle
            }
            Item { Layout.preferredHeight: 14 }

            // ── What's New (up to 5 short plain-language lines) ─────
            Text {
                Layout.fillWidth: true
                text: "What's New"
                color: appWin.textPrimary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

            Item { Layout.preferredHeight: 8 }

            Text {
                Layout.fillWidth: true
                visible: aboutWin.whatsNewLines.length === 0
                text: "Release notes are not available."
                color: appWin.textMuted
                font.family: "Inter"
                font.pixelSize: 12
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 7
                visible: aboutWin.whatsNewLines.length > 0

                Repeater {
                    model: aboutWin.whatsNewLines

                    delegate: RowLayout {
                        required property string modelData
                        Layout.fillWidth: true
                        spacing: 9

                        Rectangle {
                            Layout.preferredWidth: 5
                            Layout.preferredHeight: 5
                            Layout.topMargin: 6
                            Layout.alignment: Qt.AlignTop
                            radius: 2.5
                            color: appWin.accentColor
                        }

                        Text {
                            Layout.fillWidth: true
                            text: modelData
                            color: appWin.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 12
                            lineHeight: 1.25
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            Item { Layout.fillHeight: true }
        }
    }
}
