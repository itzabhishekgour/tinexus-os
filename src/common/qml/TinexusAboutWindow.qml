// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// TinexusAboutWindow.qml — Shared Frameless About Box (Close Only, Draggable)
// Matches Tinexus window frame & WindowControls; closes with Escape.
// "What's New" lines are read from each app's packaged whats-new.json file.
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window

Window {
    id: aboutWin
    required property var appWin
    property string appName: "Tinexus App"
    property string appIcon: "tinexus-logo"
    property string appVersion: "0.1.0"
    property string appDescription: ""
    property string appLicense: "GPL-2.0-or-later"
    property string copyrightText: "© 2026 Tinexus Contributors"
    property bool isDark: true
    property int accentIndex: 0
    property var whatsNewGroups: []

    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, accentIndex)
    readonly property color accentColor: acc.primary
    readonly property int boxWidth: appWin ? Math.min(396, Math.max(260, appWin.width - 24)) : 396
    readonly property int boxHeight: appWin ? Math.min(470, Math.max(220, appWin.height - 24)) : 470
    readonly property bool compactMode: boxHeight < 310

    readonly property var whatsNewLines: {
        var lines = [];
        var groups = aboutWin.whatsNewGroups || [];
        for (var g = 0; g < groups.length; ++g) {
            var grp = groups[g];
            var items = (grp && grp.items) ? grp.items : [];
            for (var i = 0; i < items.length; ++i) {
                lines.push(String(items[i]));
            }
        }
        return lines;
    }

    width: boxWidth
    height: boxHeight
    minimumWidth: boxWidth
    maximumWidth: boxWidth
    minimumHeight: boxHeight
    maximumHeight: boxHeight
    title: "About " + appName
    color: "transparent"
    transientParent: appWin
    flags: Qt.Window | Qt.FramelessWindowHint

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
        cornerRadius: 12
        isSharp: false
        fillColor: aboutWin.pal.bgCard
        borderColor: aboutWin.pal.borderHairline
        borderWidth: 1

        MouseArea {
            anchors.fill: parent
            z: 0
            onPressed: aboutWin.startSystemMove()
        }

        WindowControls {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 12
            anchors.rightMargin: 14
            z: 10
            targetWindow: aboutWin
            showMaximize: false
            showMinimize: false
            isDark: aboutWin.isDark
            accentIndex: aboutWin.accentIndex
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

            ColumnLayout {
                Layout.fillWidth: true
                spacing: aboutWin.compactMode ? 3 : 5

                Image {
                    id: appIconImage
                    objectName: "aboutAppIcon"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: aboutWin.compactMode ? 40 : 54
                    Layout.preferredHeight: aboutWin.compactMode ? 40 : 54
                    source: "image://tinexus/" + aboutWin.appIcon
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
                    textFormat: Text.PlainText
                    text: aboutWin.appName
                    color: aboutWin.pal.textPrimary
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
                    color: Qt.rgba(aboutWin.accentColor.r, aboutWin.accentColor.g, aboutWin.accentColor.b, 0.16)

                    Text {
                        id: verText
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        text: "v" + aboutWin.appVersion
                        color: aboutWin.accentColor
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
                    textFormat: Text.PlainText
                    text: aboutWin.appDescription
                    color: aboutWin.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                    visible: text.length > 0
                    elide: Text.ElideRight
                }

                Text {
                    id: copyrightLabel
                    objectName: "aboutCopyrightText"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: aboutWin.copyrightText + "  •  " + aboutWin.appLicense
                    color: aboutWin.pal.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            Item { Layout.preferredHeight: aboutWin.compactMode ? 9 : 14 }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: aboutWin.pal.borderHairline
            }
            Item { Layout.preferredHeight: aboutWin.compactMode ? 8 : 12 }

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: "What's New"
                color: aboutWin.pal.textPrimary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }

            Item { Layout.preferredHeight: 6 }

            Text {
                Layout.fillWidth: true
                visible: aboutWin.whatsNewLines.length === 0
                textFormat: Text.PlainText
                text: "Release notes are not available."
                color: aboutWin.pal.textSecondary
                font.family: "Inter"
                font.pixelSize: 12
            }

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
                        color: aboutWin.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)
                    }

                    contentItem: Rectangle {
                        implicitWidth: 6
                        radius: 3
                        color: whatsNewScrollBar.pressed
                               ? aboutWin.accentColor
                               : (aboutWin.isDark ? Qt.rgba(1, 1, 1, 0.36) : Qt.rgba(0, 0, 0, 0.32))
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
                                color: aboutWin.accentColor
                            }

                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: modelData
                                color: aboutWin.pal.textSecondary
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
