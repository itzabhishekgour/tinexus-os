// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesAboutPage.qml — About Tinexus Files, What's New, Shortcuts & License
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: aboutRoot
    required property var appWin

    readonly property var whatsNewGroups: [
        {
            badge: "NEW",
            badgeKind: "new",
            title: "This Computer & About Files",
            items: [
                "Added the \"This Computer\" page showing personal folders, internal and removable drives, usage bars, and 1-click Mount / safe Eject controls.",
                "Added this \"About Files\" page with version details, runtime info, release notes, keyboard shortcuts, and license info."
            ]
        },
        {
            badge: "SAFETY",
            badgeKind: "safety",
            title: "Data Safety & Reliability Fixes",
            items: [
                "Copy, move, replace, and merge are atomic and verified: pre-existing folders stay intact on Cancel, and sources are never deleted on partial or unreadable copies.",
                "Directory copy uses lexical relative paths so circular or relative symlinks never escape or target the destination root.",
                "Trash follows percent-encoded .trashinfo, writes atomically with rollback on failure, handles 246–255 byte names, and supports broken symlinks safely.",
                "Archive extract uses exclusive mkdir so a failed extract never removes a pre-existing folder; zip staging protects existing archives, prevents flag injection with -- and ./, and drains child pipes to avoid >64 KB deadlocks.",
                "Permanent delete confirms against an immutable path snapshot and keeps top-level .trashinfo intact when deleting inside a trashed subfolder.",
                "Fixed async thumbnail use-after-free and deadlock, detached storage thread safety, concurrent TagManager JSON escaping/atomic saves, and stale op callbacks after Cancel."
            ]
        },
        {
            badge: "FIXES",
            badgeKind: "fix",
            title: "Views, Modals & Navigation Fixes",
            items: [
                "Fixed the tab bar and notification banners staying latched hidden on launch.",
                "Unreadable folders now report a clear permission error instead of showing an empty folder.",
                "Column View drag/click no longer breaks mid-gesture; Shift+Click range selection works in subfolder columns, stale cursors clear, focus returns cleanly, and background menus target the clicked column.",
                "Modals block background shortcuts, wrap long filenames inside cards, validate inputs with inline errors, add Cancel to conflict prompts, fix Quick Look Fit sizing and type-mismatch warnings, and improve keyboard navigation.",
                "Gallery view avoids \"undefined\" subtitles, encodes special characters in file URLs, and falls back cleanly on corrupt images; hidden Inspector no longer runs disk I/O or duplicate thumbnail requests."
            ]
        }
    ]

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
        { keys: "Shift+Del",        desc: "Delete permanently (confirm)" },
        { keys: "Alt+Enter",        desc: "Properties / Get Info" }
    ]

    color: appWin.windowBg
    clip: true

    ScrollView {
        id: aboutScroll
        anchors.fill: parent
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        contentWidth: availableWidth
        contentHeight: aboutCol.implicitHeight + 44

        ColumnLayout {
            id: aboutCol
            x: 24
            y: 22
            width: Math.max(240, aboutScroll.availableWidth - 48)
            spacing: 18

            // ── Hero Card ───────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: heroRow.implicitHeight + 32
                radius: 12
                color: appWin.inputBg
                border.color: appWin.borderSubtle
                border.width: 1

                RowLayout {
                    id: heroRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 16
                    spacing: 16

                    Rectangle {
                        Layout.preferredWidth: 54
                        Layout.preferredHeight: 54
                        radius: 14
                        color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.16)
                        border.color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.38)
                        border.width: 1

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "folders/folder"
                            tintEnabled: false
                            size: 32
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: "Tinexus Files"
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 20
                                font.weight: Font.Bold
                            }

                            Rectangle {
                                Layout.preferredWidth: verTxt.implicitWidth + 14
                                Layout.preferredHeight: 20
                                radius: 10
                                color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.18)

                                Text {
                                    id: verTxt
                                    anchors.centerIn: parent
                                    text: typeof bridge !== "undefined" ? ("v" + bridge.appVersion) : "v0.1.0"
                                    color: appWin.accentColor
                                    font.family: "Inter"
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: "Safe, Wayland-native file manager for Tinexus OS."
                            color: appWin.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            text: (typeof bridge !== "undefined" ? bridge.osDisplayName : "Tinexus OS")
                                  + "  •  Qt " + (typeof bridge !== "undefined" ? bridge.qtRuntimeVersion : "")
                                  + "  •  License: GPL-2.0-or-later"
                            color: appWin.textMuted
                            font.family: "Inter"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            // ── What's New ──────────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    text: "WHAT'S NEW"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                Repeater {
                    model: aboutRoot.whatsNewGroups

                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: grpCol.implicitHeight + 24
                        radius: 11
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
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    Layout.preferredWidth: badgeLbl.implicitWidth + 12
                                    Layout.preferredHeight: 18
                                    radius: 5
                                    color: Qt.rgba(badgeColor.r, badgeColor.g, badgeColor.b, 0.18)

                                    Text {
                                        id: badgeLbl
                                        anchors.centerIn: parent
                                        text: modelData.badge
                                        color: badgeColor
                                        font.family: "Inter"
                                        font.pixelSize: 9
                                        font.weight: Font.Bold
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.title
                                    color: appWin.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                            }

                            Repeater {
                                model: modelData.items

                                delegate: RowLayout {
                                    required property string modelData
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Rectangle {
                                        Layout.preferredWidth: 4
                                        Layout.preferredHeight: 4
                                        Layout.topMargin: 6
                                        Layout.alignment: Qt.AlignTop
                                        radius: 2
                                        color: appWin.textMuted
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData
                                        color: appWin.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Keyboard Shortcuts ──────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    text: "KEYBOARD SHORTCUTS"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: scGrid.implicitHeight + 24
                    radius: 11
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1

                    GridLayout {
                        id: scGrid
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 12
                        columns: aboutRoot.width >= 660 ? 2 : 1
                        columnSpacing: 18
                        rowSpacing: 7

                        Repeater {
                            model: aboutRoot.shortcutsList

                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 10

                                Rectangle {
                                    Layout.preferredWidth: 118
                                    Layout.preferredHeight: 22
                                    radius: 5
                                    color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.08 : 0.05)

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.keys
                                        color: appWin.textPrimary
                                        font.family: "Monospace"
                                        font.pixelSize: 10
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.desc
                                    color: appWin.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }

            // ── License Footer ──────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: licCol.implicitHeight + 20
                radius: 10
                color: appWin.inputBg
                border.color: appWin.borderSubtle
                border.width: 1

                ColumnLayout {
                    id: licCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 4

                    Text {
                        text: "Open Source & Licensing"
                        color: appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "Tinexus Files is licensed under GPL-2.0-or-later. Shared platform libraries are licensed under Apache-2.0. Built with Qt 6 Quick."
                        color: appWin.textMuted
                        font.family: "Inter"
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }
}
