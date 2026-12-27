// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesAboutWindow.qml — Standalone About Files Window (closes with Escape)
// What's New is loaded dynamically from the packaged whats-new.json file.
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Window {
    id: aboutWin
    required property var appWin

    width: 460
    height: 540
    minimumWidth: 360
    minimumHeight: 400
    title: "About Files"
    color: appWin.windowBg
    transientParent: appWin
    flags: Qt.Dialog | Qt.WindowTitleHint | Qt.WindowCloseButtonHint | Qt.WindowSystemMenuHint

    readonly property var whatsNewGroups: (typeof bridge !== "undefined" && bridge && bridge.whatsNewEntries) ? bridge.whatsNewEntries : []
    readonly property var shortcutsList: [
        { keys: "Ctrl+T / Ctrl+W",  desc: "New / Close tab" },
        { keys: "Ctrl+I",           desc: "Toggle preview inspector" },
        { keys: "Space",            desc: "Quick Look selected item" },
        { keys: "F2",               desc: "Inline rename" },
        { keys: "Ctrl+Shift+N",     desc: "New folder" },
        { keys: "Ctrl+D",           desc: "Duplicate selection" },
        { keys: "Ctrl+Z",           desc: "Undo last action" },
        { keys: "Ctrl+F / Ctrl+L",  desc: "Search / Edit path bar" },
        { keys: "Ctrl+H",           desc: "Toggle hidden files" },
        { keys: "Ctrl+1–4",         desc: "Grid / List / Columns / Gallery" },
        { keys: "Shift+Del",        desc: "Delete permanently" },
        { keys: "Alt+Enter",        desc: "Properties / Get Info" }
    ]

    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        onActivated: aboutWin.close()
    }

    function present() {
        aboutWin.show();
        aboutWin.raise();
        aboutWin.requestActivate();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrollView {
            id: aboutScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            contentWidth: availableWidth
            contentHeight: aboutCol.implicitHeight + 32

            ColumnLayout {
                id: aboutCol
                x: 18
                y: 16
                width: Math.max(240, aboutScroll.availableWidth - 36)
                spacing: 14

                // ── Hero Card ───────────────────────────────────────
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: heroRow.implicitHeight + 26
                    radius: 12
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1

                    RowLayout {
                        id: heroRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 13
                        spacing: 12

                        Rectangle {
                            Layout.preferredWidth: 46
                            Layout.preferredHeight: 46
                            radius: 12
                            color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.16)
                            border.color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.36)
                            border.width: 1

                            TinexusVectorIcon {
                                anchors.centerIn: parent
                                name: "folders/folder"
                                tintEnabled: false
                                size: 28
                            }
                        }

                        ColumnLayout {
                            id: heroTitleCol
                            Layout.fillWidth: true
                            spacing: 3

                            Text {
                                Layout.fillWidth: true
                                text: "Tinexus Files"
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 17
                                font.weight: Font.Bold
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                Layout.maximumWidth: heroTitleCol.width
                                Layout.preferredWidth: Math.min(heroTitleCol.width, verTxt.implicitWidth + 12)
                                Layout.preferredHeight: 18
                                radius: 9
                                color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.18)

                                Text {
                                    id: verTxt
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: 6
                                    anchors.rightMargin: 6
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
                                Layout.fillWidth: true
                                text: "Safe, Wayland-native file manager for Tinexus OS."
                                color: appWin.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }

                            Text {
                                Layout.fillWidth: true
                                text: (typeof bridge !== "undefined" ? bridge.osDisplayName : "Tinexus OS")
                                      + "  •  Qt " + (typeof bridge !== "undefined" ? bridge.qtRuntimeVersion : "")
                                      + "  •  GPL-2.0-or-later"
                                color: appWin.textMuted
                                font.family: "Inter"
                                font.pixelSize: 10
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                // ── What's New (loaded from shipped whats-new.json) ─
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: "WHAT'S NEW"
                        color: appWin.textMuted
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 48
                        radius: 10
                        visible: aboutWin.whatsNewGroups.length === 0
                        color: appWin.inputBg
                        border.color: appWin.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Release notes are unavailable."
                            color: appWin.textMuted
                            font.family: "Inter"
                            font.pixelSize: 11
                        }
                    }

                    Repeater {
                        model: aboutWin.whatsNewGroups

                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: grpCol.implicitHeight + 20
                            radius: 10
                            color: appWin.inputBg
                            border.color: appWin.borderSubtle
                            border.width: 1

                            readonly property color badgeColor: modelData.badgeKind === "new"
                                                                ? appWin.accentColor
                                                                : (modelData.badgeKind === "safety" ? appWin.successColor : appWin.warningColor)

                            ColumnLayout {
                                id: grpCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 10
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 7

                                    Rectangle {
                                        Layout.preferredWidth: badgeLbl.implicitWidth + 10
                                        Layout.preferredHeight: 16
                                        radius: 4
                                        color: Qt.rgba(badgeColor.r, badgeColor.g, badgeColor.b, 0.18)

                                        Text {
                                            id: badgeLbl
                                            anchors.centerIn: parent
                                            text: modelData.badge || "NOTE"
                                            color: badgeColor
                                            font.family: "Inter"
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.title || ""
                                        color: appWin.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                }

                                Repeater {
                                    model: modelData.items || []

                                    delegate: RowLayout {
                                        required property string modelData
                                        Layout.fillWidth: true
                                        spacing: 7

                                        Rectangle {
                                            Layout.preferredWidth: 4
                                            Layout.preferredHeight: 4
                                            Layout.topMargin: 5
                                            Layout.alignment: Qt.AlignTop
                                            radius: 2
                                            color: appWin.textMuted
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData
                                            color: appWin.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Keyboard Shortcuts ──────────────────────────────
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: "KEYBOARD SHORTCUTS"
                        color: appWin.textMuted
                        font.family: "Inter"
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: scGrid.implicitHeight + 20
                        radius: 10
                        color: appWin.inputBg
                        border.color: appWin.borderSubtle
                        border.width: 1

                        GridLayout {
                            id: scGrid
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 10
                            columns: aboutWin.width >= 430 ? 2 : 1
                            columnSpacing: 12
                            rowSpacing: 6

                            Repeater {
                                model: aboutWin.shortcutsList

                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 7

                                    Rectangle {
                                        Layout.preferredWidth: 104
                                        Layout.preferredHeight: 20
                                        radius: 4
                                        color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.08 : 0.05)

                                        Text {
                                            anchors.centerIn: parent
                                            text: modelData.keys
                                            color: appWin.textPrimary
                                            font.family: "Monospace"
                                            font.pixelSize: 9
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.desc
                                        color: appWin.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                    }
                }

                // ── License ─────────────────────────────────────────
                Text {
                    Layout.fillWidth: true
                    text: "Licensed under GPL-2.0-or-later (shared libraries Apache-2.0). Built with Qt 6 Quick."
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    wrapMode: Text.WordWrap
                }
            }
        }

        // ── Bottom Bar with Close Button ────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 46
            color: appWin.sidebarBg

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: appWin.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16

                Text {
                    Layout.fillWidth: true
                    text: "Press Esc to close"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 11
                }

                Rectangle {
                    id: closeAboutBtn
                    Layout.preferredWidth: 74
                    Layout.preferredHeight: 28
                    radius: 6
                    color: closeAboutMouse.pressed ? appWin.pressBg : (closeAboutMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                    border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                    border.width: 1
                    activeFocusOnTab: true
                    Keys.onReturnPressed: aboutWin.close()
                    Keys.onEnterPressed: aboutWin.close()
                    Keys.onSpacePressed: aboutWin.close()

                    Text {
                        anchors.centerIn: parent
                        text: "Close"
                        color: appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: closeAboutMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: aboutWin.close()
                    }
                }
            }
        }
    }
}
