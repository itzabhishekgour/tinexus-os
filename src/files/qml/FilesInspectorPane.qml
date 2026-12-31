// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesInspectorPane.qml — Scrollable Right Preview & Metadata Inspector
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: universalInspector
    required property var appWin

    readonly property bool active: typeof bridge !== "undefined" && bridge.previewVisible
    Layout.preferredWidth: active ? Math.min(254, Math.max(212, Math.round(appWin.width * 0.25))) : 0
    Layout.fillHeight: true
    visible: active
    clip: true
    color: appWin.inspectorBg

    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: appWin.borderSubtle
    }

    readonly property var details: (universalInspector.active && typeof bridge !== "undefined") ? bridge.selectedItemDetails : null
    readonly property int selCount: (universalInspector.active && typeof bridge !== "undefined") ? bridge.selectedCount : 0
    readonly property bool isImage: universalInspector.details && universalInspector.details.iconKind === "image"
    readonly property bool isMediaThumb: universalInspector.details &&
                                         (universalInspector.details.iconKind === "image" ||
                                          universalInspector.details.iconKind === "pdf" ||
                                          universalInspector.details.iconKind === "video")
    readonly property bool isTextLike: universalInspector.details && !universalInspector.details.isDir && !universalInspector.isImage &&
                                       (universalInspector.details.iconKind === "code" ||
                                        universalInspector.details.iconKind === "text" ||
                                        universalInspector.details.iconKind === "file")
    readonly property string textSnippet: (universalInspector.active && universalInspector.isTextLike &&
                                           universalInspector.details && universalInspector.details.path &&
                                           typeof bridge !== "undefined" &&
                                           bridge.textPreviewPath === universalInspector.details.path)
                                          ? bridge.textPreviewContent
                                          : ""
    readonly property bool hasTextSnippet: universalInspector.isTextLike && universalInspector.textSnippet.length > 0 &&
                                           !universalInspector.textSnippet.startsWith("[Binary file")

    function syncAsyncPreview() {
        if (typeof bridge === "undefined") return;
        if (universalInspector.active && universalInspector.isTextLike &&
            universalInspector.details && universalInspector.details.path) {
            bridge.requestTextPreviewAsync(universalInspector.details.path, 2048);
        } else {
            bridge.requestTextPreviewAsync("", 2048);
        }
    }
    onActiveChanged: syncAsyncPreview()
    onDetailsChanged: syncAsyncPreview()

    ScrollView {
        id: inspScroll
        anchors.fill: parent
        anchors.leftMargin: 1
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        contentWidth: availableWidth
        contentHeight: inspCol.implicitHeight + 28

        Column {
            id: inspCol
            x: 12
            y: 12
            width: Math.max(120, inspScroll.availableWidth - 24)
            spacing: 8

            RowLayout {
                width: parent.width
                Text {
                    text: "Preview"
                    color: appWin.textSecondary
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Rectangle {
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    radius: 5
                    color: inspCloseMouse.containsMouse ? appWin.hoverBg : "transparent"
                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 10
                        color: inspCloseMouse.containsMouse ? appWin.textPrimary : appWin.textMuted
                    }
                    MouseArea {
                        id: inspCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { if (typeof bridge !== "undefined") bridge.setPreviewVisible(false); }
                    }
                }
            }

            // Multi-selection batch inspector view
            Column {
                width: parent.width
                spacing: 10
                visible: universalInspector.selCount > 1

                Rectangle {
                    width: parent.width
                    height: 92
                    radius: 8
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1
                    Column {
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: universalInspector.selCount + " items selected"
                            color: appWin.textPrimary
                            font.pixelSize: 14
                            font.bold: true
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Use actions below or right-click"
                            color: appWin.textMuted
                            font.pixelSize: 11
                        }
                    }
                }

                Rectangle {
                    width: parent.width; height: 30; radius: 6
                    color: appWin.accentColor
                    Text { anchors.centerIn: parent; text: "Compress to .zip"; color: appWin.accentBtnText; font.bold: true; font.pixelSize: 12 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: { if (typeof bridge !== "undefined") bridge.compressToZip(bridge.selectedPaths); }
                    }
                }
                Rectangle {
                    width: parent.width; height: 28; radius: 6
                    color: appWin.hoverBg
                    border.color: appWin.borderSubtle; border.width: 1
                    Text {
                        anchors.centerIn: parent
                        text: (typeof bridge !== "undefined" && bridge.isInTrash) ? "Delete All Permanently" : "Move All to Trash"
                        color: appWin.errorColor; font.pixelSize: 11
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                if (bridge.isInTrash) appWin.requestPermanentDeleteSelected();
                                else bridge.deleteSelected();
                            }
                        }
                    }
                }
            }

            // Single-item preview & metadata
            Column {
                width: parent.width
                spacing: 8
                visible: universalInspector.selCount <= 1

                // Clean, native preview stage (framed only for real media/text previews)
                Rectangle {
                    width: parent.width
                    height: (universalInspector.isMediaThumb || universalInspector.hasTextSnippet) ? 124 : 84
                    radius: 8
                    color: (universalInspector.isMediaThumb || universalInspector.hasTextSnippet)
                           ? Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.05 : 0.035)
                           : "transparent"
                    border.color: (universalInspector.isMediaThumb || universalInspector.hasTextSnippet) ? appWin.borderSubtle : "transparent"
                    border.width: (universalInspector.isMediaThumb || universalInspector.hasTextSnippet) ? 1 : 0
                    clip: true

                    Image {
                        id: inspThumbImg
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 12, 196)
                        height: parent.height - 12
                        readonly property real dpr: Math.max(1.0, Screen.devicePixelRatio || 1.0)
                        sourceSize.width: Math.max(64, Math.ceil(width * dpr))
                        sourceSize.height: Math.max(64, Math.ceil(height * dpr))
                        fillMode: Image.PreserveAspectFit
                        source: (universalInspector.active && universalInspector.isMediaThumb && universalInspector.details && universalInspector.details.path)
                                ? ("image://thumb/" + encodeURIComponent(universalInspector.details.path))
                                : ""
                        visible: universalInspector.isMediaThumb && status === Image.Ready
                        asynchronous: true
                        cache: false
                    }

                    Text {
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: !universalInspector.isMediaThumb && universalInspector.hasTextSnippet
                        textFormat: Text.PlainText
                        text: universalInspector.textSnippet
                        color: appWin.textSecondary
                        font.family: "Monospace"
                        font.pixelSize: 10
                        wrapMode: Text.WrapAnywhere
                        elide: Text.ElideRight
                        clip: true
                    }

                    FileVectorIcon {
                        anchors.centerIn: parent
                        iconKind: (universalInspector.details && universalInspector.details.iconKind) ? universalInspector.details.iconKind : "file"
                        iconName: (universalInspector.details && universalInspector.details.iconName) ? universalInspector.details.iconName : ""
                        filePath: (universalInspector.details && universalInspector.details.path) ? universalInspector.details.path : ""
                        isDir: universalInspector.details ? (universalInspector.details.isDir === true) : false
                        isSymLink: universalInspector.details ? (universalInspector.details.isSymLink === true) : false
                        iconSize: 64
                        visible: (!universalInspector.isMediaThumb || inspThumbImg.status !== Image.Ready) && !universalInspector.hasTextSnippet
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "")
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: appWin.openQuickLook(universalInspector.details.path)
                    }
                }

                Column {
                    width: parent.width
                    spacing: 2

                    Text {
                        text: (universalInspector.details && universalInspector.details.name) ? universalInspector.details.name : "No Selection"
                        color: appWin.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                    }

                    Text {
                        visible: Boolean(universalInspector.details && universalInspector.details.path)
                        text: universalInspector.details
                              ? ((universalInspector.details.kind || "File") +
                                 (universalInspector.details.isSymLink === true ? " (Link)" : "") +
                                 (universalInspector.details.sizeStr ? (" · " + universalInspector.details.sizeStr) : ""))
                              : ""
                        color: appWin.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: appWin.borderSubtle
                }

                Grid {
                    columns: 2
                    width: parent.width
                    rowSpacing: 5
                    columnSpacing: 8
                    readonly property real valW: Math.max(80, parent.width - 70)

                    Text { text: "Kind"; color: appWin.textMuted; font.pixelSize: 11; width: 62 }
                    Text {
                        text: universalInspector.details
                              ? ((universalInspector.details.kind || "--") +
                                 (universalInspector.details.isSymLink === true ? " (Link)" : ""))
                              : "--"
                        color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW
                    }

                    Text {
                        text: "Target"
                        visible: Boolean(universalInspector.details && universalInspector.details.isSymLink === true)
                        color: appWin.textMuted; font.pixelSize: 11; width: 62
                    }
                    Text {
                        text: (universalInspector.details && universalInspector.details.symLinkTarget)
                              ? universalInspector.details.symLinkTarget : "--"
                        textFormat: Text.PlainText
                        visible: Boolean(universalInspector.details && universalInspector.details.isSymLink === true)
                        color: appWin.accentColor; font.pixelSize: 11; elide: Text.ElideMiddle; width: parent.valW
                    }

                    Text {
                        text: (universalInspector.details && universalInspector.details.isDir === true) ? "Contents" : "Size"
                        color: appWin.textMuted; font.pixelSize: 11; width: 62
                    }
                    Text { text: universalInspector.details ? (universalInspector.details.sizeStr || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Created"; color: appWin.textMuted; font.pixelSize: 11; width: 62 }
                    Text { text: (universalInspector.details && universalInspector.details.created) ? universalInspector.details.created : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Modified"; color: appWin.textMuted; font.pixelSize: 11; width: 62 }
                    Text { text: universalInspector.details ? (universalInspector.details.modified || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Where"; color: appWin.textMuted; font.pixelSize: 11; width: 62 }
                    Text { text: (universalInspector.details && universalInspector.details.fullPath) ? universalInspector.details.fullPath : "--"; color: appWin.textSecondary; font.pixelSize: 10; elide: Text.ElideMiddle; width: parent.valW }
                }

                // Compact native secondary action row (replaces oversized full-width CTA button)
                RowLayout {
                    width: parent.width
                    spacing: 6
                    visible: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "")

                    Rectangle {
                        Layout.fillWidth: true
                        height: 26; radius: 6
                        color: inspOpenMouse.pressed ? appWin.pressBg : (inspOpenMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                        border.color: appWin.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Open"; color: appWin.textPrimary; font.pixelSize: 11; font.weight: Font.Medium }
                        MouseArea {
                            id: inspOpenMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (universalInspector.details && typeof bridge !== "undefined") {
                                    bridge.openItem(universalInspector.details.path, universalInspector.details.isDir);
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 26; radius: 6
                        color: inspInfoMouse.pressed ? appWin.pressBg : (inspInfoMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                        border.color: appWin.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Properties"; color: appWin.textPrimary; font.pixelSize: 11; font.weight: Font.Medium }
                        MouseArea {
                            id: inspInfoMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (universalInspector.details) appWin.openGetInfo(universalInspector.details.path);
                            }
                        }
                    }

                    Rectangle {
                        width: 26; height: 26; radius: 6
                        color: inspTrashMouse.pressed ? appWin.pressBg : (inspTrashMouse.containsMouse ? Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.14) : appWin.inputBg)
                        border.color: appWin.borderSubtle; border.width: 1
                        TinexusToolTip {
                            darkMode: appWin.isDark
                            visible: inspTrashMouse.containsMouse
                            text: (typeof bridge !== "undefined" && bridge.isInTrash) ? "Delete Permanently" : "Move to Trash"
                            delay: 350
                        }
                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: (typeof bridge !== "undefined" && bridge.isInTrash) ? "actions/empty-trash" : "actions/delete"
                            size: 13
                            color: appWin.errorColor
                        }
                        MouseArea {
                            id: inspTrashMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (universalInspector.details && typeof bridge !== "undefined") {
                                    if (bridge.isInTrash) appWin.requestPermanentDeleteSingle(universalInspector.details.path);
                                    else bridge.deleteItem(universalInspector.details.path);
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    width: parent.width; height: 26; radius: 6
                    color: inspOwMouse.pressed ? appWin.pressBg : (inspOwMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                    border.color: appWin.borderSubtle; border.width: 1
                    visible: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "" && !universalInspector.details.isDir)
                    Text { anchors.centerIn: parent; text: "Open With..."; color: appWin.textPrimary; font.pixelSize: 11 }
                    MouseArea {
                        id: inspOwMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.openOpenWithDialog(universalInspector.details.path)
                    }
                }
            }
        }
    }
}
