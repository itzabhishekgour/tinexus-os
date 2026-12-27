// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesAboutWindow.qml — Compact Frameless About Box (Close Only, Draggable)
// Matches Tinexus window frame & WindowControls; closes with Escape.
// "What's New" lines are read from the packaged whats-new.json file.
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: aboutWin
    required property var appWin

    readonly property int boxWidth: appWin ? Math.min(396, Math.max(260, appWin.width - 24)) : 396
    readonly property int boxHeight: appWin ? Math.min(470, Math.max(220, appWin.height - 24)) : 470
    readonly property bool compactMode: boxHeight < 310

    width: boxWidth
    height: boxHeight
    minimumWidth: boxWidth
    maximumWidth: boxWidth
    minimumHeight: boxHeight
    maximumHeight: boxHeight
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
            for (var i = 0; i < items.length; ++i) {
                lines.push(String(items[i]));
            }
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
            anchors.leftMargin: 24
            anchors.rightMargin: 24
            anchors.topMargin: aboutWin.compactMode ? 14 : 22
            anchors.bottomMargin: aboutWin.compactMode ? 14 : 18
            spacing: 0
            z: 2

            // ── Centred Identity Block (Fixed) ──────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: aboutWin.compactMode ? 3 : 5

                Image {
                    id: appIconImage
                    objectName: "aboutAppIcon"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: aboutWin.compactMode ? 40 : 54
                    Layout.preferredHeight: aboutWin.compactMode ? 40 : 54
                    source: "image://tinexus/tinexus-files"
                    sourceSize: Qt.size(108, 108)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }

                Item { Layout.preferredHeight: aboutWin.compactMode ? 0 : 2 }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: "Tinexus Files"
                    color: appWin.textPrimary
                    font.family: "Inter"
                    font.pixelSize: aboutWin.compactMode ? 17 : 19
                    font.weight: Font.Bold
                }

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: Math.max(80, bodyCol.width - 16)
                    Layout.preferredWidth: Math.min(Math.max(80, bodyCol.width - 16), verText.implicitWidth + 16)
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
                    elide: Text.ElideRight
                }

                Text {
                    id: copyrightText
                    objectName: "aboutCopyrightText"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: "© 2026 Tinexus Contributors  •  GPL-2.0-or-later"
                    color: appWin.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            // ── Divider ─────────────────────────────────────────────
            Item { Layout.preferredHeight: aboutWin.compactMode ? 9 : 14 }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: appWin.borderSubtle
            }
            Item { Layout.preferredHeight: aboutWin.compactMode ? 8 : 12 }

            // ── What's New Header (Fixed) ───────────────────────────
            Text {
                Layout.fillWidth: true
                text: "What's New"
                color: appWin.textPrimary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

            Item { Layout.preferredHeight: 6 }

            Text {
                Layout.fillWidth: true
                visible: aboutWin.whatsNewLines.length === 0
                text: "Release notes are not available."
                color: appWin.textSecondary
                font.family: "Inter"
                font.pixelSize: 12
            }

            // ── Scrollable What's New List (Only this scrolls) ──────
            Flickable {
                id: whatsNewFlick
                objectName: "whatsNewFlick"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: aboutWin.whatsNewLines.length > 0
                clip: true
                contentWidth: width
                contentHeight: whatsNewCol.implicitHeight
                boundsBehavior: Flickable.StopAtBounds

                readonly property bool needsScroll: contentHeight > height + 1

                ScrollBar.vertical: ScrollBar {
                    id: whatsNewScrollBar
                    objectName: "whatsNewScrollBar"
                    policy: whatsNewFlick.needsScroll ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    active: whatsNewFlick.needsScroll
                    width: 6
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom

                    background: Rectangle {
                        implicitWidth: 6
                        radius: 3
                        color: appWin.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)
                    }

                    contentItem: Rectangle {
                        implicitWidth: 6
                        radius: 3
                        color: whatsNewScrollBar.pressed
                               ? appWin.accentColor
                               : (appWin.isDark ? Qt.rgba(1, 1, 1, 0.36) : Qt.rgba(0, 0, 0, 0.32))
                    }
                }

                ColumnLayout {
                    id: whatsNewCol
                    width: whatsNewFlick.needsScroll ? Math.max(0, whatsNewFlick.width - 14) : whatsNewFlick.width
                    spacing: 7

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
            }
        }
    }
}
