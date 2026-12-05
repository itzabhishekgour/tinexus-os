// ============================================================================
// FilesInspectorPane.qml — Scrollable Right Preview & Metadata Inspector
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: universalInspector
    required property var appWin

    readonly property bool active: typeof bridge !== "undefined" && bridge.previewVisible
    Layout.preferredWidth: active ? Math.min(260, Math.max(210, Math.round(appWin.width * 0.27))) : 0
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

    readonly property var details: typeof bridge !== "undefined" ? bridge.selectedItemDetails : null
    readonly property int selCount: typeof bridge !== "undefined" ? bridge.selectedCount : 0
    readonly property bool isImage: universalInspector.details && universalInspector.details.iconKind === "image"
    readonly property bool isTextLike: universalInspector.details && !universalInspector.details.isDir && !universalInspector.isImage &&
                                       (universalInspector.details.iconKind === "code" ||
                                        universalInspector.details.iconKind === "text" ||
                                        universalInspector.details.iconKind === "file")
    readonly property string textSnippet: (universalInspector.isTextLike && universalInspector.details.path && typeof bridge !== "undefined")
                                          ? bridge.readTextPreview(universalInspector.details.path, 2048)
                                          : ""
    readonly property bool hasTextSnippet: universalInspector.isTextLike && universalInspector.textSnippet.length > 0 &&
                                           !universalInspector.textSnippet.startsWith("[Binary file")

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
                    text: "PREVIEW INSPECTOR"
                    color: appWin.textMuted
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                Rectangle {
                    width: 22; height: 22; radius: 5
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

                Rectangle {
                    width: parent.width
                    height: 92
                    radius: 8
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1
                    clip: true

                    Image {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 16, 160)
                        height: Math.min(parent.height - 12, 80)
                        fillMode: Image.PreserveAspectFit
                        source: universalInspector.isImage ? ("file://" + universalInspector.details.path) : ""
                        visible: universalInspector.isImage
                        asynchronous: true
                        cache: true
                    }

                    Text {
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: !universalInspector.isImage && universalInspector.hasTextSnippet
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
                        isDir: universalInspector.details ? (universalInspector.details.isDir === true) : false
                        isSymLink: universalInspector.details ? (universalInspector.details.isSymLink === true) : false
                        iconSize: 54
                        visible: !universalInspector.isImage && !universalInspector.hasTextSnippet
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "")
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: appWin.openQuickLook(universalInspector.details.path)
                    }
                }

                Text {
                    text: (universalInspector.details && universalInspector.details.name) ? universalInspector.details.name : "No Selection"
                    color: appWin.textPrimary
                    font.pixelSize: 14
                    font.bold: true
                    elide: Text.ElideMiddle
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                }

                Rectangle {
                    width: parent.width
                    height: 1
                    color: appWin.borderSubtle
                }

                Grid {
                    columns: 2
                    width: parent.width
                    rowSpacing: 4
                    columnSpacing: 8
                    readonly property real valW: Math.max(80, parent.width - 78)

                    Text { text: "Kind:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: universalInspector.details ? (universalInspector.details.kind || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Size:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: universalInspector.details ? (universalInspector.details.sizeStr || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Created:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: (universalInspector.details && universalInspector.details.created) ? universalInspector.details.created : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Modified:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: universalInspector.details ? (universalInspector.details.modified || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Permissions:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: (universalInspector.details && universalInspector.details.permissions) ? universalInspector.details.permissions : "--"; color: appWin.textPrimary; font.pixelSize: 11; font.family: "Monospace"; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Owner:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: (universalInspector.details && universalInspector.details.owner) ? (universalInspector.details.owner + (universalInspector.details.group ? " (" + universalInspector.details.group + ")" : "")) : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideRight; width: parent.valW }

                    Text { text: "Where:"; color: appWin.textMuted; font.pixelSize: 11; font.weight: Font.Medium; width: 70 }
                    Text { text: (universalInspector.details && universalInspector.details.fullPath) ? universalInspector.details.fullPath : "--"; color: appWin.textMuted; font.pixelSize: 10; elide: Text.ElideMiddle; width: parent.valW }
                }

                Rectangle {
                    width: parent.width; height: 28; radius: 6
                    color: appWin.accentColor
                    visible: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "")
                    Text { anchors.centerIn: parent; text: "Open"; color: appWin.accentBtnText; font.bold: true; font.pixelSize: 12 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (universalInspector.details && typeof bridge !== "undefined") {
                                bridge.openItem(universalInspector.details.path, universalInspector.details.isDir);
                            }
                        }
                    }
                }

                Rectangle {
                    width: parent.width; height: 28; radius: 6
                    color: appWin.hoverBg
                    border.color: appWin.borderSubtle; border.width: 1
                    visible: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "" && !universalInspector.details.isDir)
                    Text { anchors.centerIn: parent; text: "Open With..."; color: appWin.textPrimary; font.pixelSize: 11 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.openOpenWithDialog(universalInspector.details.path)
                    }
                }

                Rectangle {
                    width: parent.width; height: 28; radius: 6
                    color: appWin.hoverBg
                    border.color: appWin.borderSubtle; border.width: 1
                    visible: Boolean(universalInspector.details && universalInspector.details.path && universalInspector.details.path !== "")
                    Text {
                        anchors.centerIn: parent
                        text: (typeof bridge !== "undefined" && bridge.isInTrash) ? "Delete Permanently" : "Move to Trash"
                        color: appWin.errorColor; font.pixelSize: 11
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (universalInspector.details && typeof bridge !== "undefined") {
                                if (bridge.isInTrash) appWin.requestPermanentDeleteSingle(universalInspector.details.path);
                                else bridge.deleteItem(universalInspector.details.path);
                            }
                        }
                    }
                }
            }
        }
    }
}
