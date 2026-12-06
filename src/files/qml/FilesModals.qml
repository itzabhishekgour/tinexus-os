// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesModals.qml — QuickLook, GetInfo, NewFolder, Rename, Confirm, Progress, Conflict
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: modalsRoot
    required property var appWin

    property alias newFolderInput: newFolderInput
    property alias renameInput: renameInput

    anchors.fill: parent
    z: 110

    // ── 3A. QuickLook Preview Modal (Space) ─────────────────────────
    Rectangle {
        id: quickLookModal
        opacity: appWin.quickLookVisible ? 1.0 : 0.0
        visible: opacity > 0.01 || appWin.quickLookVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.72)
        z: 110
        Behavior on opacity { NumberAnimation { duration: appWin.quickLookVisible ? 160 : 110; easing.type: appWin.quickLookVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property var details: (visible && typeof bridge !== "undefined" && appWin.quickLookTarget !== "")
                                       ? bridge.getFileDetails(appWin.quickLookTarget)
                                       : null
        readonly property bool isImage: details && details.iconKind === "image"
        readonly property bool isThumbPreviewable: details && !details.isDir && (details.iconKind === "pdf" || details.iconKind === "video")
        readonly property bool isTextLike: details && !details.isDir && !isImage &&
                                           (details.iconKind === "code" || details.iconKind === "text" || details.iconKind === "file")
        readonly property string textBody: (visible && isTextLike && typeof bridge !== "undefined")
                                           ? bridge.readTextPreview(appWin.quickLookTarget, 16384)
                                           : ""
        property bool zoomActual: false
        onVisibleChanged: if (!visible) zoomActual = false

        MouseArea {
            anchors.fill: parent
            enabled: appWin.quickLookVisible
            acceptedButtons: Qt.AllButtons
            onClicked: appWin.quickLookVisible = false
        }

        Rectangle {
            width: Math.min(parent.width - 80, 620)
            height: Math.min(parent.height - 64, 460)
            anchors.centerIn: parent
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1
            scale: appWin.quickLookVisible ? 1.0 : 0.95
            Behavior on scale { NumberAnimation { duration: appWin.quickLookVisible ? 160 : 110; easing.type: appWin.quickLookVisible ? Easing.OutCubic : Easing.InCubic } }

            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Text {
                        text: quickLookModal.details ? quickLookModal.details.name : "Quick Look"
                        color: appWin.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }

                    Text {
                        text: quickLookModal.details ? (quickLookModal.details.kind + " • " + quickLookModal.details.sizeStr) : ""
                        color: appWin.textSecondary
                        font.pixelSize: 11
                    }

                    Rectangle {
                        width: 58; height: 26; radius: 6
                        visible: quickLookModal.isImage
                        color: quickLookModal.zoomActual ? appWin.selectedBg : appWin.hoverBg
                        border.color: quickLookModal.zoomActual ? appWin.accentColor : appWin.borderSubtle
                        border.width: 1
                        Text { anchors.centerIn: parent; text: quickLookModal.zoomActual ? "Fit" : "100%"; color: appWin.textPrimary; font.pixelSize: 11 }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: quickLookModal.zoomActual = !quickLookModal.zoomActual
                        }
                    }

                    Rectangle {
                        width: 64; height: 26; radius: 6; color: appWin.accentColor
                        visible: quickLookModal.details !== null
                        Text { anchors.centerIn: parent; text: "Open"; color: appWin.accentBtnText; font.pixelSize: 11; font.bold: true }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (quickLookModal.details && typeof bridge !== "undefined") {
                                    bridge.openItem(quickLookModal.details.path, quickLookModal.details.isDir);
                                }
                                appWin.quickLookVisible = false;
                            }
                        }
                    }

                    Rectangle {
                        width: 26; height: 26; radius: 6; color: qlCloseMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        TinexusVectorIcon { anchors.centerIn: parent; name: "close"; size: 10; color: appWin.textPrimary }
                        MouseArea {
                            id: qlCloseMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: appWin.quickLookVisible = false
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 8
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    clip: true

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: quickLookModal.isImage
                        clip: true

                        Image {
                            id: qlImg
                            width: quickLookModal.zoomActual && implicitWidth > 0
                                   ? implicitWidth
                                   : Math.max(120, quickLookModal.width - 130)
                            height: quickLookModal.zoomActual && implicitHeight > 0
                                    ? implicitHeight
                                    : Math.max(120, quickLookModal.height - 120)
                            fillMode: quickLookModal.zoomActual ? Image.Pad : Image.PreserveAspectFit
                            asynchronous: true
                            cache: true
                            source: quickLookModal.isImage ? ("file://" + quickLookModal.details.path) : ""
                        }
                    }

                    Image {
                        id: qlThumbImg
                        anchors.fill: parent
                        anchors.margins: 16
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        cache: true
                        visible: quickLookModal.isThumbPreviewable && status === Image.Ready
                        sourceSize.width: 256
                        sourceSize.height: 256
                        source: quickLookModal.isThumbPreviewable
                                ? ("image://thumb/" + encodeURIComponent(quickLookModal.details.path))
                                : ""
                    }

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 10
                        visible: quickLookModal.isTextLike && quickLookModal.textBody.length > 0
                        clip: true

                        TextArea {
                            readOnly: true
                            text: quickLookModal.textBody
                            color: appWin.textPrimary
                            font.family: "Monospace"
                            font.pixelSize: 11
                            wrapMode: TextEdit.Wrap
                            background: null
                        }
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 10
                        visible: !quickLookModal.isImage &&
                                 !(quickLookModal.isThumbPreviewable && qlThumbImg.status === Image.Ready) &&
                                 !(quickLookModal.isTextLike && quickLookModal.textBody.length > 0)

                        FileVectorIcon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            iconKind: quickLookModal.details ? quickLookModal.details.iconKind : "file"
                            iconName: (quickLookModal.details && quickLookModal.details.iconName) ? quickLookModal.details.iconName : ""
                            isDir: quickLookModal.details ? quickLookModal.details.isDir : false
                            iconSize: 96
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: quickLookModal.details ? (quickLookModal.details.fullPath || "") : ""
                            color: appWin.textSecondary
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                            width: 440
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }
        }
    }

    // ── 3B. Get Info Modal ──────────────────────────────────────────
    Rectangle {
        id: getInfoModal
        opacity: appWin.getInfoVisible ? 1.0 : 0.0
        visible: opacity > 0.01 || appWin.getInfoVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.65)
        z: 110
        Behavior on opacity { NumberAnimation { duration: appWin.getInfoVisible ? 160 : 110; easing.type: appWin.getInfoVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property var details: (visible && typeof bridge !== "undefined" && appWin.getInfoTarget !== "")
                                       ? (void(bridge.fileList), bridge.getFileDetails(appWin.getInfoTarget))
                                       : null

        MouseArea {
            anchors.fill: parent
            enabled: appWin.getInfoVisible
            acceptedButtons: Qt.AllButtons
            onClicked: appWin.getInfoVisible = false
        }

        Rectangle {
            width: Math.min(parent.width - 32, 396)
            height: Math.min(parent.height - 32, infoModalCol.implicitHeight + 32)
            anchors.centerIn: parent
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1
            scale: appWin.getInfoVisible ? 1.0 : 0.95
            Behavior on scale { NumberAnimation { duration: appWin.getInfoVisible ? 160 : 110; easing.type: appWin.getInfoVisible ? Easing.OutCubic : Easing.InCubic } }

            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

            Column {
                id: infoModalCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 16
                spacing: 12

                RowLayout {
                    width: parent.width
                    FileVectorIcon {
                        iconKind: getInfoModal.details ? getInfoModal.details.iconKind : "file"
                        iconName: (getInfoModal.details && getInfoModal.details.iconName) ? getInfoModal.details.iconName : ""
                        isDir: getInfoModal.details ? getInfoModal.details.isDir : false
                        iconSize: 36
                    }
                    Column {
                        Layout.fillWidth: true
                        Text {
                            text: getInfoModal.details ? getInfoModal.details.name : ""
                            color: appWin.textPrimary; font.pixelSize: 14; font.bold: true; elide: Text.ElideMiddle; width: parent.width
                        }
                        Text {
                            text: {
                                if (!getInfoModal.details) return "";
                                var sz = (getInfoModal.details.isDir && typeof bridge !== "undefined" &&
                                          bridge.computedFolderSizePath === getInfoModal.details.path &&
                                          bridge.computedFolderSizeStr !== "")
                                         ? bridge.computedFolderSizeStr
                                         : getInfoModal.details.sizeStr;
                                return getInfoModal.details.kind + " • " + sz;
                            }
                            color: appWin.textSecondary; font.pixelSize: 11
                        }
                    }
                }

                Rectangle { width: parent.width; height: 1; color: appWin.borderSubtle }

                Grid {
                    columns: 2
                    width: parent.width
                    rowSpacing: 7
                    columnSpacing: 12

                    Text { text: "Where:"; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: getInfoModal.details ? (getInfoModal.details.fullPath || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideMiddle; width: 245 }
                    Text { text: "Target:"; visible: Boolean(getInfoModal.details && getInfoModal.details.isSymLink); color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.symLinkTarget) ? getInfoModal.details.symLinkTarget : "--"; visible: Boolean(getInfoModal.details && getInfoModal.details.isSymLink); color: appWin.accentColor; font.pixelSize: 11; elide: Text.ElideMiddle; width: 245 }
                    Text { text: "Created:"; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.created) ? getInfoModal.details.created : "--"; color: appWin.textPrimary; font.pixelSize: 11 }
                    Text { text: "Modified:"; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: getInfoModal.details ? (getInfoModal.details.modified || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11 }
                    Text { text: "Owner:"; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.owner) ? (getInfoModal.details.owner + (getInfoModal.details.group ? " (" + getInfoModal.details.group + ")" : "")) : "--"; color: appWin.textPrimary; font.pixelSize: 11 }
                    Text { text: "Mode:"; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.permissions) ? (getInfoModal.details.permissions + " (" + (getInfoModal.details.modeOctal || "000") + ")") : "--"; color: appWin.textPrimary; font.pixelSize: 11; font.family: "Monospace" }
                }

                Rectangle { width: parent.width; height: 1; color: appWin.borderSubtle }

                // Interactive Permissions (chmod) Controls
                Column {
                    width: parent.width
                    spacing: 6
                    visible: getInfoModal.details !== null

                    RowLayout {
                        width: parent.width
                        TinexusVectorIcon { name: "actions/permissions"; size: 13; color: appWin.textSecondary }
                        Text { text: "Permissions (Click to toggle)"; color: appWin.textSecondary; font.pixelSize: 11; font.weight: Font.Medium; Layout.fillWidth: true }
                    }

                    Repeater {
                        model: [
                            { scope: "Owner", rKey: "ownerRead", wKey: "ownerWrite", xKey: "ownerExec" },
                            { scope: "Group", rKey: "groupRead", wKey: "groupWrite", xKey: "groupExec" },
                            { scope: "Others", rKey: "otherRead", wKey: "otherWrite", xKey: "otherExec" }
                        ]
                        delegate: RowLayout {
                            width: infoModalCol.width
                            spacing: 6
                            readonly property var scopeInfo: modelData

                            Text {
                                text: scopeInfo.scope
                                color: appWin.textMuted
                                font.pixelSize: 11
                                Layout.preferredWidth: 56
                            }

                            Repeater {
                                model: [
                                    { label: "Read", key: scopeInfo.rKey },
                                    { label: "Write", key: scopeInfo.wKey },
                                    { label: "Exec", key: scopeInfo.xKey }
                                ]
                                delegate: Rectangle {
                                    readonly property bool activeBit: Boolean(getInfoModal.details && getInfoModal.details[modelData.key] === true)
                                    Layout.fillWidth: true
                                    height: 24
                                    radius: 5
                                    color: activeBit ? appWin.selectedBg : (pBitMouse.containsMouse ? appWin.hoverBg : "transparent")
                                    border.color: activeBit ? appWin.accentColor : appWin.borderSubtle
                                    border.width: 1
                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: activeBit ? appWin.accentColor : appWin.textSecondary
                                        font.pixelSize: 10
                                        font.weight: activeBit ? Font.DemiBold : Font.Normal
                                    }
                                    MouseArea {
                                        id: pBitMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (!getInfoModal.details || typeof bridge === "undefined") return;
                                            var d = getInfoModal.details;
                                            var uR = (modelData.key === "ownerRead") ? !d.ownerRead : (d.ownerRead === true);
                                            var uW = (modelData.key === "ownerWrite") ? !d.ownerWrite : (d.ownerWrite === true);
                                            var uX = (modelData.key === "ownerExec") ? !d.ownerExec : (d.ownerExec === true);
                                            var gR = (modelData.key === "groupRead") ? !d.groupRead : (d.groupRead === true);
                                            var gW = (modelData.key === "groupWrite") ? !d.groupWrite : (d.groupWrite === true);
                                            var gX = (modelData.key === "groupExec") ? !d.groupExec : (d.groupExec === true);
                                            var oR = (modelData.key === "otherRead") ? !d.otherRead : (d.otherRead === true);
                                            var oW = (modelData.key === "otherWrite") ? !d.otherWrite : (d.otherWrite === true);
                                            var oX = (modelData.key === "otherExec") ? !d.otherExec : (d.otherExec === true);
                                            bridge.setPermissions(d.path, uR, uW, uX, gR, gW, gX, oR, oW, oX);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    width: 80; height: 28; radius: 6; color: appWin.accentColor; anchors.right: parent.right
                    Text { anchors.centerIn: parent; text: "Done"; color: appWin.accentBtnText; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.getInfoVisible = false }
                }
            }
        }
    }

    // ── 4. New Folder Dialog Modal ──────────────────────────────────
    Rectangle {
        visible: appWin.newFolderDialogVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.6)
        z: 100

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 320)
            height: 140
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Text { text: "New Folder Name:"; color: appWin.textPrimary; font.pixelSize: 13; font.bold: true }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 6
                    color: appWin.inputBg
                    border.color: appWin.accentColor
                    border.width: 1

                    TextInput {
                        id: newFolderInput
                        anchors.fill: parent
                        anchors.margins: 6
                        color: appWin.textPrimary
                        font.pixelSize: 13
                        focus: appWin.newFolderDialogVisible
                        text: "Untitled Folder"
                        selectByMouse: true
                        Keys.onReturnPressed: {
                            if (typeof bridge !== "undefined") bridge.createNewFolder(text);
                            appWin.newFolderDialogVisible = false;
                        }
                        Keys.onEscapePressed: appWin.newFolderDialogVisible = false
                    }
                }

                Row {
                    spacing: 10
                    anchors.right: parent.right

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: appWin.hoverBg; border.color: appWin.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.newFolderDialogVisible = false }
                    }

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: appWin.accentColor
                        Text { anchors.centerIn: parent; text: "Create"; color: appWin.accentBtnText; font.bold: true; font.pixelSize: 12 }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.createNewFolder(newFolderInput.text);
                                appWin.newFolderDialogVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 5. Rename Dialog Modal ──────────────────────────────────────
    Rectangle {
        visible: appWin.renameDialogVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.6)
        z: 100

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 320)
            height: 140
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1

            Column {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Text { text: "Rename Item:"; color: appWin.textPrimary; font.pixelSize: 13; font.bold: true }

                Rectangle {
                    width: parent.width
                    height: 32
                    radius: 6
                    color: appWin.inputBg
                    border.color: appWin.accentColor
                    border.width: 1

                    TextInput {
                        id: renameInput
                        anchors.fill: parent
                        anchors.margins: 6
                        color: appWin.textPrimary
                        font.pixelSize: 13
                        focus: appWin.renameDialogVisible
                        text: appWin.renameTarget.split("/").pop()
                        selectByMouse: true
                        Keys.onReturnPressed: {
                            if (typeof bridge !== "undefined") bridge.renameItem(appWin.renameTarget, text);
                            appWin.renameDialogVisible = false;
                        }
                        Keys.onEscapePressed: appWin.renameDialogVisible = false
                    }
                }

                Row {
                    spacing: 10
                    anchors.right: parent.right

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: appWin.hoverBg; border.color: appWin.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.renameDialogVisible = false }
                    }

                    Rectangle {
                        width: 70; height: 28; radius: 6; color: appWin.accentColor
                        Text { anchors.centerIn: parent; text: "Rename"; color: appWin.accentBtnText; font.bold: true; font.pixelSize: 12 }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.renameItem(appWin.renameTarget, renameInput.text);
                                appWin.renameDialogVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 5A. Permanent Delete / Empty Trash Confirmation Modal ────────
    Rectangle {
        id: confirmDestroyModal
        visible: appWin.confirmDestroyVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.62)
        z: 260

        MouseArea {
            anchors.fill: parent
            enabled: appWin.confirmDestroyVisible
            acceptedButtons: Qt.AllButtons
            onClicked: appWin.confirmDestroyVisible = false
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 380)
            height: Math.min(parent.height - 32, confirmDestroyCol.implicitHeight + 36)
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1

            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

            ColumnLayout {
                id: confirmDestroyCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 18
                spacing: 14

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        width: 34; height: 34; radius: 8
                        color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.16)
                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "delete-forever"
                            size: 18
                            color: appWin.errorColor
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: appWin.confirmDestroyTitle
                        color: appWin.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                        wrapMode: Text.WordWrap
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: appWin.confirmDestroyBody
                    color: appWin.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        width: 80; height: 30; radius: 6
                        color: cdCancelMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: appWin.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                        MouseArea {
                            id: cdCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: appWin.confirmDestroyVisible = false
                        }
                    }

                    Rectangle {
                        width: 136; height: 30; radius: 6
                        color: appWin.errorColor
                        opacity: cdConfirmMouse.containsMouse ? 0.88 : 1.0
                        Text {
                            anchors.centerIn: parent
                            text: appWin.confirmDestroyButtonLabel
                            color: "#FFFFFF"
                            font.pixelSize: 12
                            font.bold: true
                        }
                        MouseArea {
                            id: cdConfirmMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                var mode = appWin.confirmDestroyMode;
                                var tgt = appWin.confirmDestroyTarget;
                                appWin.confirmDestroyVisible = false;
                                if (typeof bridge === "undefined") return;
                                if (mode === "empty_trash") {
                                    bridge.emptyTrash(true);
                                } else if (mode === "perm_single") {
                                    bridge.deleteItem(tgt, true);
                                } else if (mode === "perm_selected") {
                                    bridge.deleteSelected(true);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── 5B. Open With App Chooser Modal ─────────────────────────────
    Rectangle {
        id: openWithOverlay
        visible: appWin.openWithDialogVisible
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.62)
        z: 250

        MouseArea {
            anchors.fill: parent
            enabled: appWin.openWithDialogVisible
            onClicked: appWin.openWithDialogVisible = false
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 390)
            height: Math.min(parent.height - 32, Math.min(460, openWithCol.implicitHeight + 32))
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                id: openWithCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                ColumnLayout {
                    spacing: 2
                    Text {
                        text: "Open With Application"
                        color: appWin.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                    }
                    Text {
                        text: appWin.openWithTarget.split("/").pop() + (appWin.openWithMime !== "" ? ("  (" + appWin.openWithMime + ")") : "")
                        color: appWin.textMuted
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: appWin.borderSubtle }

                ListView {
                    id: openWithList
                    Layout.fillWidth: true
                    Layout.preferredHeight: 230
                    clip: true
                    spacing: 4
                    model: appWin.openWithShowAll
                           ? appWin.openWithRecommended.concat(appWin.openWithAllApps)
                           : appWin.openWithRecommended

                    delegate: Rectangle {
                        width: openWithList.width
                        height: 36
                        radius: 6
                        readonly property bool isChosen: appWin.openWithSelectedExec === modelData.exec &&
                                                         appWin.openWithSelectedDesktop === modelData.desktopFile
                        color: isChosen ? appWin.accentColor : (owRowMouse.containsMouse ? appWin.hoverBg : "transparent")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: modelData.name || "Application"
                                color: isChosen ? appWin.accentBtnText : appWin.textPrimary
                                font.pixelSize: 12
                                font.weight: modelData.isDefault ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: modelData.isDefault === true
                                width: defTxt.implicitWidth + 10
                                height: 18
                                radius: 4
                                color: isChosen ? Qt.rgba(appWin.accentBtnText.r, appWin.accentBtnText.g, appWin.accentBtnText.b, 0.20) : Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.16)
                                Text {
                                    id: defTxt
                                    anchors.centerIn: parent
                                    text: "Default"
                                    color: isChosen ? appWin.accentBtnText : appWin.accentColor
                                    font.pixelSize: 10
                                    font.weight: Font.Medium
                                }
                            }
                        }

                        MouseArea {
                            id: owRowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                appWin.openWithSelectedExec = modelData.exec || "";
                                appWin.openWithSelectedDesktop = modelData.desktopFile || "";
                            }
                            onDoubleClicked: {
                                appWin.openWithSelectedExec = modelData.exec || "";
                                appWin.openWithSelectedDesktop = modelData.desktopFile || "";
                                if (typeof bridge !== "undefined" && appWin.openWithSelectedExec !== "") {
                                    bridge.openWithApp(appWin.openWithTarget,
                                                       appWin.openWithSelectedExec,
                                                       appWin.openWithSelectedDesktop,
                                                       appWin.openWithSetDefault);
                                    appWin.openWithDialogVisible = false;
                                }
                            }
                        }
                    }
                }

                // Expand all applications toggle
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: appWin.openWithShowAll ? "Show Recommended Only" : ("Show All Applications (" + appWin.openWithAllApps.length + ")")
                        color: appWin.accentColor
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: appWin.openWithShowAll = !appWin.openWithShowAll
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Set as default checkbox
                    Item {
                        implicitWidth: alwaysUseRow.implicitWidth
                        implicitHeight: 20

                        Row {
                            id: alwaysUseRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle {
                                width: 14; height: 14; radius: 3
                                anchors.verticalCenter: parent.verticalCenter
                                color: appWin.openWithSetDefault ? appWin.accentColor : "transparent"
                                border.color: appWin.openWithSetDefault ? appWin.accentColor : appWin.textMuted
                                border.width: 1.5
                                TinexusVectorIcon {
                                    visible: appWin.openWithSetDefault
                                    anchors.centerIn: parent
                                    name: "check"; size: 9; color: appWin.accentBtnText
                                }
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Always use"
                                color: appWin.textSecondary
                                font.pixelSize: 11
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: appWin.openWithSetDefault = !appWin.openWithSetDefault
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        width: 74; height: 28; radius: 6; color: appWin.hoverBg
                        border.color: appWin.borderSubtle; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.openWithDialogVisible = false }
                    }

                    Rectangle {
                        width: 74; height: 28; radius: 6
                        color: appWin.openWithSelectedExec !== "" ? appWin.accentColor : appWin.hoverBg
                        Text {
                            anchors.centerIn: parent
                            text: "Open"
                            color: appWin.openWithSelectedExec !== "" ? appWin.accentBtnText : appWin.textMuted
                            font.bold: true
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: appWin.openWithSelectedExec !== ""
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.openWithApp(appWin.openWithTarget,
                                                       appWin.openWithSelectedExec,
                                                       appWin.openWithSelectedDesktop,
                                                       appWin.openWithSetDefault);
                                }
                                appWin.openWithDialogVisible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Phase 2A: Async File Operation Progress Toast / Card ────────────────
    Rectangle {
        id: operationCard
        visible: typeof bridge !== "undefined" && bridge.isOperating
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 20
        width: 320
        height: 74
        radius: 10
        color: appWin.modalBg
        border.color: appWin.borderSubtle
        border.width: 1
        z: 9999

        Column {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 6

            Row {
                width: parent.width
                spacing: 8

                Text {
                    id: opTitle
                    text: typeof bridge !== "undefined" ? bridge.currentOperationName : "Working..."
                    color: appWin.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                    width: parent.width - cancelBtn.width - 8
                    anchors.verticalCenter: parent.verticalCenter
                }

                Rectangle {
                    id: cancelBtn
                    width: 54
                    height: 20
                    radius: 4
                    color: cancelMouse.containsMouse ? appWin.errorColor : appWin.hoverBg
                    border.color: appWin.borderSubtle
                    border.width: 1
                    anchors.verticalCenter: parent.verticalCenter

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: cancelMouse.containsMouse ? "#FFFFFF" : appWin.textPrimary
                        font.pixelSize: 11
                    }

                    MouseArea {
                        id: cancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") {
                                bridge.cancelCurrentOperation()
                            }
                        }
                    }
                }
            }

            // Progress bar track
            Rectangle {
                width: parent.width
                height: 6
                radius: 3
                color: appWin.hoverBg

                Rectangle {
                    height: parent.height
                    radius: 3
                    color: appWin.accentColor
                    width: parent.width * (typeof bridge !== "undefined" ? Math.min(Math.max(bridge.operationProgress, 0.0), 1.0) : 0.0)

                    Behavior on width {
                        NumberAnimation { duration: 100 }
                    }
                }
            }

            // Telemetry label: % and speed
            RowLayout {
                width: parent.width

                Text {
                    text: {
                        if (typeof bridge === "undefined") return "0%"
                        var pct = Math.round(bridge.operationProgress * 100)
                        return pct + "%"
                    }
                    color: appWin.textSecondary
                    font.pixelSize: 10
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: typeof bridge !== "undefined" && bridge.operationSpeedStr !== "" ? bridge.operationSpeedStr : ""
                    color: appWin.successColor
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }
    }

    // =========================================================================
    // PHASE 2B: INTERACTIVE CONFLICT RESOLUTION MODAL DIALOG
    // =========================================================================
    Rectangle {
        id: conflictModalOverlay
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, 0.65)
        visible: typeof bridge !== "undefined" && bridge.conflictDialogVisible
        z: 9999

        // Consume mouse clicks so underlying window cannot be clicked
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            preventStealing: true
        }

        // Modal Dialog Card
        Rectangle {
            id: conflictCard
            width: Math.min(parent.width - 32, 480)
            height: Math.min(parent.height - 32, cardContent.height + 40)
            radius: 12
            color: appWin.modalBg
            border.color: appWin.borderSubtle
            border.width: 1
            anchors.centerIn: parent

            Column {
                id: cardContent
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 16

                // Header with Warning / Duplicate Icon
                Row {
                    spacing: 12
                    width: parent.width

                    Rectangle {
                        width: 36
                        height: 36
                        radius: 8
                        color: (typeof bridge !== "undefined" && bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch)
                               ? Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.15)
                               : Qt.rgba(appWin.warningColor.r, appWin.warningColor.g, appWin.warningColor.b, 0.15)

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: (typeof bridge !== "undefined" && bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch) ? "actions/info" : "actions/duplicate"
                            size: 18
                            color: (typeof bridge !== "undefined" && bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch) ? appWin.errorColor : appWin.warningColor
                        }
                    }

                    Column {
                        width: parent.width - 48
                        spacing: 4

                        Text {
                            text: {
                                var name = (typeof bridge !== "undefined" && bridge.conflictDetails) ? (bridge.conflictDetails.fileName || "") : "";
                                return "An item named \"" + name + "\" already exists."
                            }
                            color: appWin.textPrimary
                            font.pixelSize: 14
                            font.bold: true
                            elide: Text.ElideMiddle
                            width: parent.width
                        }

                        Text {
                            text: "Do you want to replace it with the new item you are pasting?"
                            color: appWin.textSecondary
                            font.pixelSize: 12
                            width: parent.width
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // Type mismatch warning banner (Safeguard)
                Rectangle {
                    width: parent.width
                    height: typeMismatchCol.height + 16
                    radius: 8
                    color: Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.12)
                    border.color: appWin.errorColor
                    visible: typeof bridge !== "undefined" && bridge.conflictDetails ? Boolean(bridge.conflictDetails.isTypeMismatch) : false

                    Column {
                        id: typeMismatchCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 4

                        Text {
                            text: "WARNING: Type Mismatch (Folder vs File)"
                            color: appWin.errorColor
                            font.pixelSize: 11
                            font.bold: true
                        }

                        Text {
                            text: {
                                if (typeof bridge === "undefined" || !bridge.conflictDetails) return "";
                                var count = bridge.conflictDetails.destDirItemCount || 0;
                                var sizeStr = bridge.conflictDetails.destDirTotalSizeStr || "0 B";
                                return "Replacing this folder will permanently delete all " + count + " items (" + sizeStr + ") inside it."
                            }
                            color: appWin.textPrimary
                            font.pixelSize: 11
                            width: parent.width
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // Comparison Cards (Existing vs Incoming)
                Row {
                    width: parent.width
                    spacing: 12

                    // Existing Item Card
                    Rectangle {
                        width: (parent.width - 12) / 2
                        height: 72
                        radius: 8
                        color: appWin.hoverBg
                        border.color: appWin.borderSubtle
                        border.width: 1

                        Column {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4

                            Text {
                                text: "Existing Item"
                                color: appWin.textSecondary
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.destSizeStr || "0 B") : ""
                                color: appWin.textPrimary
                                font.pixelSize: 12
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.destMtimeStr || "") : ""
                                color: appWin.textMuted
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }
                    }

                    // Incoming Item Card
                    Rectangle {
                        width: (parent.width - 12) / 2
                        height: 72
                        radius: 8
                        color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.10)
                        border.color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.28)
                        border.width: 1

                        Column {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4

                            Text {
                                text: "Incoming Item"
                                color: appWin.accentColor
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.sourceSizeStr || "0 B") : ""
                                color: appWin.textPrimary
                                font.pixelSize: 12
                                font.bold: true
                            }

                            Text {
                                text: typeof bridge !== "undefined" && bridge.conflictDetails ? (bridge.conflictDetails.sourceMtimeStr || "") : ""
                                color: appWin.textMuted
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }
                    }
                }

                // "Apply to all" checkbox (disabled if type mismatch)
                Row {
                    spacing: 8
                    visible: !(typeof bridge !== "undefined" && bridge.conflictDetails && Boolean(bridge.conflictDetails.isTypeMismatch))

                    Rectangle {
                        width: 16
                        height: 16
                        radius: 4
                        color: (typeof bridge !== "undefined" && bridge.applyToAll) ? appWin.accentColor : appWin.hoverBg
                        border.color: (typeof bridge !== "undefined" && bridge.applyToAll) ? appWin.accentColor : appWin.borderSubtle
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: "check"
                            size: 11
                            color: appWin.accentBtnText
                            visible: typeof bridge !== "undefined" && bridge.applyToAll
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.applyToAll = !bridge.applyToAll;
                                }
                            }
                        }
                    }

                    Text {
                        text: "Apply to all conflicts in this operation"
                        color: appWin.textSecondary
                        font.pixelSize: 12
                        anchors.verticalCenter: parent.verticalCenter

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.applyToAll = !bridge.applyToAll;
                                }
                            }
                        }
                    }
                }

                // Action Buttons Row: Skip, Keep Both, Replace
                Row {
                    width: parent.width
                    spacing: 10

                    Item {
                        width: parent.width - (skipBtn.width + keepBtn.width + replaceBtn.width + 20)
                    }

                    // Skip Button
                    Rectangle {
                        id: skipBtn
                        width: 80
                        height: 32
                        radius: 6
                        color: skipMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: appWin.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Skip"
                            color: appWin.textPrimary
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: skipMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.resolveConflict(0, bridge.applyToAll); // 0 = Skip
                                }
                            }
                        }
                    }

                    // Keep Both Button
                    Rectangle {
                        id: keepBtn
                        width: 96
                        height: 32
                        radius: 6
                        color: keepMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: appWin.borderSubtle
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            text: "Keep Both"
                            color: appWin.textPrimary
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: keepMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.resolveConflict(2, bridge.applyToAll); // 2 = KeepBoth
                                }
                            }
                        }
                    }

                    // Replace Button
                    Rectangle {
                        id: replaceBtn
                        width: 86
                        height: 32
                        radius: 6
                        color: appWin.accentColor
                        opacity: replaceMouse.containsMouse ? 0.88 : 1.0

                        Text {
                            anchors.centerIn: parent
                            text: "Replace"
                            color: appWin.accentBtnText
                            font.pixelSize: 12
                            font.bold: true
                        }

                        MouseArea {
                            id: replaceMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.resolveConflict(1, bridge.applyToAll); // 1 = Replace
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
