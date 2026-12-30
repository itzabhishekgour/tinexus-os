// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesModals.qml — QuickLook, GetInfo, NewFolder, Rename, Confirm, Progress, Conflict
// ============================================================================
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: modalsRoot
    required property var appWin

    property alias newFolderInput: newFolderInput
    property alias renameInput: renameInput

    anchors.fill: parent
    z: 300

    // ── 3A. QuickLook Preview Modal (Space) ─────────────────────────
    BaseModal {
        id: quickLookModal
        open: appWin.quickLookVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: Math.min(width - 80, 620)
        cardHeight: Math.min(height - 64, 460)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.72
        initialFocusItem: qlCloseBtn
        onCloseRequested: appWin.quickLookVisible = false
        onClosed: zoomActual = false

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
                        id: qlZoomBtn
                        width: 58; height: 26; radius: 6
                        visible: quickLookModal.isImage
                        activeFocusOnTab: true
                        color: quickLookModal.zoomActual ? appWin.selectedBg : appWin.hoverBg
                        border.color: activeFocus ? appWin.accentColor : (quickLookModal.zoomActual ? appWin.accentColor : appWin.borderSubtle)
                        border.width: activeFocus ? 2 : 1
                        Keys.onReturnPressed: quickLookModal.zoomActual = !quickLookModal.zoomActual
                        Keys.onEnterPressed: quickLookModal.zoomActual = !quickLookModal.zoomActual
                        Keys.onSpacePressed: quickLookModal.zoomActual = !quickLookModal.zoomActual
                        Text { anchors.centerIn: parent; text: quickLookModal.zoomActual ? "Fit" : "100%"; color: appWin.textPrimary; font.pixelSize: 11 }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: quickLookModal.zoomActual = !quickLookModal.zoomActual
                        }
                    }

                    Rectangle {
                        id: qlOpenBtn
                        width: 64; height: 26; radius: 6; color: appWin.accentColor
                        visible: quickLookModal.details !== null
                        activeFocusOnTab: true
                        border.color: activeFocus ? appWin.accentBtnText : "transparent"
                        border.width: activeFocus ? 2 : 0
                        Rectangle {
                            visible: qlOpenBtn.activeFocus
                            anchors.fill: parent; anchors.margins: -3; radius: 8
                            color: "transparent"; border.color: appWin.accentColor; border.width: 2
                        }
                        function triggerQlOpen() {
                            if (quickLookModal.details && typeof bridge !== "undefined") {
                                bridge.openItem(quickLookModal.details.path, quickLookModal.details.isDir);
                            }
                            appWin.quickLookVisible = false;
                        }
                        Keys.onReturnPressed: triggerQlOpen()
                        Keys.onEnterPressed: triggerQlOpen()
                        Keys.onSpacePressed: triggerQlOpen()
                        Text { anchors.centerIn: parent; text: "Open"; color: appWin.accentBtnText; font.pixelSize: 11; font.bold: true }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: qlOpenBtn.triggerQlOpen()
                        }
                    }

                    Rectangle {
                        id: qlCloseBtn
                        width: 26; height: 26; radius: 6; color: qlCloseMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        activeFocusOnTab: true
                        border.color: activeFocus ? appWin.accentColor : "transparent"
                        border.width: activeFocus ? 2 : 0
                        Keys.onReturnPressed: appWin.quickLookVisible = false
                        Keys.onEnterPressed: appWin.quickLookVisible = false
                        Keys.onSpacePressed: appWin.quickLookVisible = false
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
                        id: qlScrollView
                        anchors.fill: parent
                        anchors.margins: 8
                        visible: quickLookModal.isImage && qlImg.status !== Image.Error
                        clip: true

                        Image {
                            id: qlImg
                            width: quickLookModal.zoomActual && implicitWidth > 0
                                   ? implicitWidth
                                   : Math.max(120, qlScrollView.availableWidth)
                            height: quickLookModal.zoomActual && implicitHeight > 0
                                    ? implicitHeight
                                    : Math.max(120, qlScrollView.availableHeight)
                            sourceSize.width: quickLookModal.zoomActual ? 0 : 1280
                            sourceSize.height: quickLookModal.zoomActual ? 0 : 1280
                            fillMode: quickLookModal.zoomActual ? Image.Pad : Image.PreserveAspectFit
                            asynchronous: true
                            cache: false
                            source: (quickLookModal.open && quickLookModal.isImage) ? appWin.fileUrl(quickLookModal.details.path) : ""
                        }
                    }

                    Image {
                        id: qlThumbImg
                        anchors.fill: parent
                        anchors.margins: 16
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        cache: false
                        visible: quickLookModal.isThumbPreviewable && status === Image.Ready
                        sourceSize.width: 256
                        sourceSize.height: 256
                        source: (quickLookModal.open && quickLookModal.isThumbPreviewable)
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
                        visible: (!quickLookModal.isImage || qlImg.status === Image.Error) &&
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

    // ── 3B. Get Info Modal ──────────────────────────────────────────
    BaseModal {
        id: getInfoModal
        open: appWin.getInfoVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: Math.min(width - 32, 396)
        cardHeight: Math.min(height - 32, infoModalCol.implicitHeight + 32)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.65
        initialFocusItem: getInfoDoneBtn
        onCloseRequested: appWin.getInfoVisible = false

        readonly property bool isMulti: appWin.getInfoPaths && appWin.getInfoPaths.length > 1
        readonly property var multiSummary: {
            if (!visible || !isMulti || typeof bridge === "undefined") return null;
            return bridge.getMultiFileSummary(appWin.getInfoPaths);
        }
        readonly property var details: {
            if (!visible || isMulti || typeof bridge === "undefined" || appWin.getInfoTarget === "") return null;
            const _rev = bridge.fileListRevision;
            return bridge.getFileDetails(appWin.getInfoTarget);
        }
        property string permError: ""
        onClosed: {
            permError = "";
            appWin.getInfoPaths = [];
        }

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
                        iconKind: getInfoModal.isMulti ? "folder" : (getInfoModal.details ? getInfoModal.details.iconKind : "file")
                        iconName: getInfoModal.isMulti ? "" : ((getInfoModal.details && getInfoModal.details.iconName) ? getInfoModal.details.iconName : "")
                        isDir: getInfoModal.isMulti ? true : (getInfoModal.details ? getInfoModal.details.isDir : false)
                        iconSize: 36
                    }
                    Column {
                        Layout.fillWidth: true
                        Text {
                            text: getInfoModal.isMulti
                                  ? (getInfoModal.multiSummary ? (getInfoModal.multiSummary.count + " items selected") : (appWin.getInfoPaths.length + " items selected"))
                                  : (getInfoModal.details ? getInfoModal.details.name : "")
                            textFormat: Text.PlainText
                            color: appWin.textPrimary; font.pixelSize: 14; font.bold: true; elide: Text.ElideMiddle; width: parent.width
                        }
                        Text {
                            text: {
                                if (getInfoModal.isMulti) {
                                    return getInfoModal.multiSummary ? getInfoModal.multiSummary.sizeStr : "";
                                }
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

                    Text { text: getInfoModal.isMulti ? "Location:" : "Where:"; color: appWin.textMuted; font.pixelSize: 11 }
                    Text {
                        text: getInfoModal.isMulti
                              ? (getInfoModal.multiSummary ? (getInfoModal.multiSummary.location || "--") : "--")
                              : (getInfoModal.details ? (getInfoModal.details.fullPath || "--") : "--")
                        textFormat: Text.PlainText
                        color: appWin.textPrimary; font.pixelSize: 11; elide: Text.ElideMiddle; width: 245
                    }
                    Text { text: "Target:"; visible: !getInfoModal.isMulti && Boolean(getInfoModal.details && getInfoModal.details.isSymLink); color: appWin.textMuted; font.pixelSize: 11 }
                    Text { text: (getInfoModal.details && getInfoModal.details.symLinkTarget) ? getInfoModal.details.symLinkTarget : "--"; textFormat: Text.PlainText; visible: !getInfoModal.isMulti && Boolean(getInfoModal.details && getInfoModal.details.isSymLink); color: appWin.accentColor; font.pixelSize: 11; elide: Text.ElideMiddle; width: 245 }
                    Text { text: "Created:"; visible: !getInfoModal.isMulti; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { visible: !getInfoModal.isMulti; text: (getInfoModal.details && getInfoModal.details.created) ? getInfoModal.details.created : "--"; color: appWin.textPrimary; font.pixelSize: 11 }
                    Text { text: "Modified:"; visible: !getInfoModal.isMulti; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { visible: !getInfoModal.isMulti; text: getInfoModal.details ? (getInfoModal.details.modified || "--") : "--"; color: appWin.textPrimary; font.pixelSize: 11 }
                    Text { text: "Owner:"; visible: !getInfoModal.isMulti; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { visible: !getInfoModal.isMulti; text: (getInfoModal.details && getInfoModal.details.owner) ? (getInfoModal.details.owner + (getInfoModal.details.group ? " (" + getInfoModal.details.group + ")" : "")) : "--"; color: appWin.textPrimary; font.pixelSize: 11 }
                    Text { text: "Mode:"; visible: !getInfoModal.isMulti; color: appWin.textMuted; font.pixelSize: 11 }
                    Text { visible: !getInfoModal.isMulti; text: (getInfoModal.details && getInfoModal.details.permissions) ? (getInfoModal.details.permissions + " (" + (getInfoModal.details.modeOctal || "000") + ")") : "--"; color: appWin.textPrimary; font.pixelSize: 11; font.family: "Monospace" }
                }

                Rectangle {
                    visible: getInfoModal.isMulti && getInfoModal.multiSummary !== null
                    width: parent.width
                    height: Math.min(130, Math.max(36, (getInfoModal.multiSummary && getInfoModal.multiSummary.names ? getInfoModal.multiSummary.names.length : 0) * 20 + 10))
                    radius: 8
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1
                    clip: true

                    ListView {
                        anchors.fill: parent
                        anchors.margins: 5
                        model: (getInfoModal.multiSummary && getInfoModal.multiSummary.names) ? getInfoModal.multiSummary.names : []
                        delegate: Text {
                            required property string modelData
                            width: ListView.view.width
                            height: 20
                            text: "• " + modelData
                            textFormat: Text.PlainText
                            color: appWin.textPrimary
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Rectangle { width: parent.width; height: 1; color: appWin.borderSubtle; visible: !getInfoModal.isMulti }

                // Interactive Permissions (chmod) Controls
                Column {
                    width: parent.width
                    spacing: 6
                    visible: !getInfoModal.isMulti && getInfoModal.details !== null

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
                                    activeFocusOnTab: true
                                    color: activeBit ? appWin.selectedBg : (pBitMouse.containsMouse ? appWin.hoverBg : "transparent")
                                    border.color: activeFocus ? appWin.accentColor : (activeBit ? appWin.accentColor : appWin.borderSubtle)
                                    border.width: activeFocus ? 2 : 1
                                    function toggleBit() {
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
                                        if (!bridge.setPermissions(d.path, uR, uW, uX, gR, gW, gX, oR, oW, oX)) {
                                            getInfoModal.permError = bridge.operationError || "Cannot change permissions.";
                                        } else {
                                            getInfoModal.permError = "";
                                        }
                                    }
                                    Keys.onReturnPressed: toggleBit()
                                    Keys.onEnterPressed: toggleBit()
                                    Keys.onSpacePressed: toggleBit()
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
                                        onClicked: parent.toggleBit()
                                    }
                                }
                            }
                        }
                    }
                }

                Text {
                    width: parent.width
                    visible: getInfoModal.permError !== ""
                    text: getInfoModal.permError
                    textFormat: Text.PlainText
                    color: appWin.errorColor
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }

                Rectangle {
                    id: getInfoDoneBtn
                    width: 80; height: 28; radius: 6; color: appWin.accentColor; anchors.right: parent.right
                    activeFocusOnTab: true
                    border.color: activeFocus ? appWin.accentBtnText : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Rectangle {
                        visible: getInfoDoneBtn.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: 8
                        color: "transparent"; border.color: appWin.accentColor; border.width: 2
                    }
                    Keys.onReturnPressed: appWin.getInfoVisible = false
                    Keys.onEnterPressed: appWin.getInfoVisible = false
                    Keys.onSpacePressed: appWin.getInfoVisible = false
                    Text { anchors.centerIn: parent; text: "Done"; color: appWin.accentBtnText; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.getInfoVisible = false }
                }
            }
    }

    // ── 4. New Folder Dialog Modal ──────────────────────────────────
    BaseModal {
        id: newFolderModal
        open: appWin.newFolderDialogVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: Math.min(width - 32, 320)
        cardHeight: Math.max(140, newFolderCol.implicitHeight + 32)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.6
        initialFocusItem: newFolderInput
        onCloseRequested: {
            appWin.newFolderTargetDir = "";
            appWin.newFolderDialogVisible = false;
        }
        onOpened: {
            newFolderModal.errorMsg = "";
            newFolderInput.text = "Untitled Folder";
            newFolderInput.selectAll();
        }

        Column {
            id: newFolderCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 10

            Text { text: "New Folder Name:"; color: appWin.textPrimary; font.pixelSize: 13; font.bold: true }

            Rectangle {
                width: parent.width
                height: 32
                radius: 6
                clip: true
                color: appWin.inputBg
                border.color: newFolderModal.errorMsg !== "" ? appWin.errorColor : appWin.accentColor
                border.width: 1

                TextInput {
                    id: newFolderInput
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    color: appWin.textPrimary
                    font.pixelSize: 13
                    text: "Untitled Folder"
                    selectByMouse: true
                    onTextChanged: newFolderModal.errorMsg = ""
                    Keys.onReturnPressed: newFolderModal.submit()
                    Keys.onEnterPressed: newFolderModal.submit()
                }
            }

            Text {
                width: parent.width
                visible: newFolderModal.errorMsg !== ""
                text: newFolderModal.errorMsg
                color: appWin.errorColor
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }

            Row {
                spacing: 10
                anchors.right: parent.right

                Rectangle {
                    width: 70; height: 28; radius: 6; color: appWin.hoverBg
                    border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle; border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    Keys.onReturnPressed: { appWin.newFolderTargetDir = ""; appWin.newFolderDialogVisible = false; }
                    Keys.onEnterPressed: { appWin.newFolderTargetDir = ""; appWin.newFolderDialogVisible = false; }
                    Keys.onSpacePressed: { appWin.newFolderTargetDir = ""; appWin.newFolderDialogVisible = false; }
                    Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { appWin.newFolderTargetDir = ""; appWin.newFolderDialogVisible = false; } }
                }

                Rectangle {
                    id: nfCreateBtn
                    width: 70; height: 28; radius: 6; color: appWin.accentColor
                    border.color: activeFocus ? appWin.accentBtnText : "transparent"; border.width: activeFocus ? 2 : 0
                    Rectangle {
                        visible: nfCreateBtn.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: 8
                        color: "transparent"; border.color: appWin.accentColor; border.width: 2
                    }
                    activeFocusOnTab: true
                    Keys.onReturnPressed: newFolderModal.submit()
                    Keys.onEnterPressed: newFolderModal.submit()
                    Keys.onSpacePressed: newFolderModal.submit()
                    Text { anchors.centerIn: parent; text: "Create"; color: appWin.accentBtnText; font.bold: true; font.pixelSize: 12 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: newFolderModal.submit()
                    }
                }
            }
        }
        property string errorMsg: ""
        function submit() {
            var name = newFolderInput.text.trim();
            if (name === "" || name === "." || name === ".." || name.indexOf("/") !== -1) {
                errorMsg = "Enter a valid folder name.";
                return;
            }
            if (typeof bridge !== "undefined") {
                var ok = appWin.newFolderTargetDir !== ""
                    ? bridge.createNewFolderIn(appWin.newFolderTargetDir, name)
                    : bridge.createNewFolder(name);
                if (!ok) {
                    errorMsg = bridge.operationError !== "" ? bridge.operationError : "Failed to create folder.";
                    return;
                }
            }
            errorMsg = "";
            appWin.newFolderTargetDir = "";
            appWin.newFolderDialogVisible = false;
        }
    }

    // ── 5. Rename Dialog Modal ──────────────────────────────────────
    BaseModal {
        id: renameModal
        open: appWin.renameDialogVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: Math.min(width - 32, 320)
        cardHeight: Math.max(140, renameCol.implicitHeight + 32)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.6
        initialFocusItem: renameInput
        onCloseRequested: appWin.renameDialogVisible = false
        onOpened: {
            renameModal.errorMsg = "";
            renameInput.text = appWin.renameTarget.split("/").pop();
            renameInput.selectAll();
        }
        property string errorMsg: ""
        function submit() {
            var name = renameInput.text.trim();
            if (name === "" || name === "." || name === ".." || name.indexOf("/") !== -1) {
                errorMsg = "Enter a valid item name.";
                return;
            }
            if (typeof bridge !== "undefined" && !bridge.renameItem(appWin.renameTarget, name)) {
                errorMsg = bridge.operationError !== "" ? bridge.operationError : "Failed to rename item.";
                return;
            }
            errorMsg = "";
            appWin.renameDialogVisible = false;
        }

        Column {
            id: renameCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 10

            Text { text: "Rename Item:"; color: appWin.textPrimary; font.pixelSize: 13; font.bold: true }

            Rectangle {
                width: parent.width
                height: 32
                radius: 6
                clip: true
                color: appWin.inputBg
                border.color: renameModal.errorMsg !== "" ? appWin.errorColor : appWin.accentColor
                border.width: 1

                TextInput {
                    id: renameInput
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    color: appWin.textPrimary
                    font.pixelSize: 13
                    text: appWin.renameTarget.split("/").pop()
                    selectByMouse: true
                    onTextChanged: renameModal.errorMsg = ""
                    Keys.onReturnPressed: renameModal.submit()
                    Keys.onEnterPressed: renameModal.submit()
                }
            }

            Text {
                width: parent.width
                visible: renameModal.errorMsg !== ""
                text: renameModal.errorMsg
                color: appWin.errorColor
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }

            Row {
                spacing: 10
                anchors.right: parent.right

                Rectangle {
                    width: 70; height: 28; radius: 6; color: appWin.hoverBg
                    border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle; border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    Keys.onReturnPressed: appWin.renameDialogVisible = false
                    Keys.onEnterPressed: appWin.renameDialogVisible = false
                    Keys.onSpacePressed: appWin.renameDialogVisible = false
                    Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.renameDialogVisible = false }
                }

                Rectangle {
                    id: rnConfirmBtn
                    width: 70; height: 28; radius: 6; color: appWin.accentColor
                    border.color: activeFocus ? appWin.accentBtnText : "transparent"; border.width: activeFocus ? 2 : 0
                    Rectangle {
                        visible: rnConfirmBtn.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: 8
                        color: "transparent"; border.color: appWin.accentColor; border.width: 2
                    }
                    activeFocusOnTab: true
                    Keys.onReturnPressed: renameModal.submit()
                    Keys.onEnterPressed: renameModal.submit()
                    Keys.onSpacePressed: renameModal.submit()
                    Text { anchors.centerIn: parent; text: "Rename"; color: appWin.accentBtnText; font.bold: true; font.pixelSize: 12 }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: renameModal.submit()
                    }
                }
            }
        }
    }

    // ── 5A. Permanent Delete / Empty Trash Confirmation Modal ────────
    BaseModal {
        id: confirmDestroyModal
        open: appWin.confirmDestroyVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: false
        closeOnEscape: true
        cardWidth: Math.min(width - 32, 380)
        cardHeight: Math.min(height - 32, confirmDestroyCol.implicitHeight + 36)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.62
        initialFocusItem: cdCancelBtn
        onCloseRequested: {
            appWin.confirmDestroyPaths = [];
            appWin.confirmDestroyVisible = false;
        }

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
                        wrapMode: Text.WrapAnywhere
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: appWin.confirmDestroyBody
                    color: appWin.textSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WrapAnywhere
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Item { Layout.fillWidth: true }

                    Rectangle {
                        id: cdCancelBtn
                        objectName: "confirmDestroyCancelBtn"
                        width: 80; height: 30; radius: 6
                        color: cdCancelMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle; border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        KeyNavigation.tab: cdConfirmBtn
                        KeyNavigation.backtab: cdConfirmBtn
                        KeyNavigation.right: cdConfirmBtn
                        KeyNavigation.left: cdConfirmBtn
                        Keys.onReturnPressed: { appWin.confirmDestroyPaths = []; appWin.confirmDestroyVisible = false; }
                        Keys.onEnterPressed: { appWin.confirmDestroyPaths = []; appWin.confirmDestroyVisible = false; }
                        Keys.onSpacePressed: { appWin.confirmDestroyPaths = []; appWin.confirmDestroyVisible = false; }
                        Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12; font.weight: cdCancelBtn.activeFocus ? Font.DemiBold : Font.Normal }
                        MouseArea {
                            id: cdCancelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                appWin.confirmDestroyPaths = [];
                                appWin.confirmDestroyVisible = false;
                            }
                        }
                    }

                    Rectangle {
                        id: cdConfirmBtn
                        objectName: "confirmDestroyConfirmBtn"
                        width: 136; height: 30; radius: 6
                        color: appWin.errorColor
                        border.color: activeFocus ? "#FFFFFF" : "transparent"; border.width: activeFocus ? 2 : 0
                        Rectangle {
                            visible: cdConfirmBtn.activeFocus
                            anchors.fill: parent; anchors.margins: -3; radius: 8
                            color: "transparent"; border.color: appWin.errorColor; border.width: 2
                        }
                        activeFocusOnTab: true
                        KeyNavigation.tab: cdCancelBtn
                        KeyNavigation.backtab: cdCancelBtn
                        KeyNavigation.left: cdCancelBtn
                        KeyNavigation.right: cdCancelBtn
                        opacity: cdConfirmMouse.containsMouse ? 0.88 : 1.0
                        function triggerConfirm() {
                            var mode = appWin.confirmDestroyMode;
                            var tgt = appWin.confirmDestroyTarget;
                            var pathsSnapshot = appWin.confirmDestroyPaths.slice();
                            appWin.confirmDestroyPaths = [];
                            appWin.confirmDestroyVisible = false;
                            if (typeof bridge === "undefined") return;
                            if (mode === "empty_trash") {
                                bridge.emptyTrash(true);
                            } else if (mode === "perm_single") {
                                bridge.deleteItem(tgt, true);
                            } else if (mode === "perm_selected") {
                                bridge.deletePathsPermanently(pathsSnapshot, true);
                            }
                        }
                        Keys.onReturnPressed: triggerConfirm()
                        Keys.onEnterPressed: triggerConfirm()
                        Keys.onSpacePressed: triggerConfirm()
                        Text {
                            anchors.centerIn: parent
                            text: appWin.confirmDestroyButtonLabel
                            color: "#FFFFFF"
                            font.pixelSize: 12
                            font.bold: true
                        }
                        MouseArea {
                            id: cdConfirmMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: cdConfirmBtn.triggerConfirm()
                        }
                    }
                }
            }
    }

    // ── 5B. Open With App Chooser Modal ─────────────────────────────
    BaseModal {
        id: openWithOverlay
        open: appWin.openWithDialogVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: Math.min(width - 32, 390)
        cardHeight: Math.min(height - 32, Math.min(460, openWithCol.implicitHeight + 32))
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.62
        initialFocusItem: openWithList
        onCloseRequested: appWin.openWithDialogVisible = false

        ColumnLayout {
                id: openWithCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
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
                    activeFocusOnTab: true
                    model: appWin.openWithShowAll
                           ? appWin.openWithRecommended.concat(appWin.openWithAllApps)
                           : appWin.openWithRecommended
                    Keys.onUpPressed: {
                        if (count <= 0) return;
                        currentIndex = Math.max(0, currentIndex - 1);
                        var it = model[currentIndex];
                        if (it) {
                            appWin.openWithSelectedExec = it.exec || "";
                            appWin.openWithSelectedDesktop = it.desktopFile || "";
                        }
                    }
                    Keys.onDownPressed: {
                        if (count <= 0) return;
                        currentIndex = Math.min(count - 1, currentIndex + 1);
                        var it = model[currentIndex];
                        if (it) {
                            appWin.openWithSelectedExec = it.exec || "";
                            appWin.openWithSelectedDesktop = it.desktopFile || "";
                        }
                    }
                    Keys.onReturnPressed: owOpenBtn.triggerOpen()
                    Keys.onEnterPressed: owOpenBtn.triggerOpen()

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
                                openWithList.currentIndex = index;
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
                        visible: appWin.openWithRecommended.length > 0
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
                    Rectangle {
                        implicitWidth: alwaysUseRow.implicitWidth + 8
                        implicitHeight: 22
                        radius: 4
                        color: "transparent"
                        activeFocusOnTab: true
                        border.color: activeFocus ? appWin.accentColor : "transparent"
                        border.width: activeFocus ? 2 : 0
                        Keys.onReturnPressed: appWin.openWithSetDefault = !appWin.openWithSetDefault
                        Keys.onEnterPressed: appWin.openWithSetDefault = !appWin.openWithSetDefault
                        Keys.onSpacePressed: appWin.openWithSetDefault = !appWin.openWithSetDefault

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
                        Layout.preferredWidth: 74
                        Layout.preferredHeight: 28
                        radius: 6
                        color: appWin.hoverBg
                        border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        Keys.onReturnPressed: appWin.openWithDialogVisible = false
                        Keys.onEnterPressed: appWin.openWithDialogVisible = false
                        Keys.onSpacePressed: appWin.openWithDialogVisible = false
                        Text { anchors.centerIn: parent; text: "Cancel"; color: appWin.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: appWin.openWithDialogVisible = false }
                    }

                    Rectangle {
                        id: owOpenBtn
                        Layout.preferredWidth: 74
                        Layout.preferredHeight: 28
                        radius: 6
                        color: appWin.openWithSelectedExec !== "" ? appWin.accentColor : appWin.hoverBg
                        border.color: activeFocus ? appWin.accentBtnText : "transparent"; border.width: activeFocus ? 2 : 0
                        Rectangle {
                            visible: owOpenBtn.activeFocus
                            anchors.fill: parent; anchors.margins: -3; radius: 8
                            color: "transparent"; border.color: appWin.accentColor; border.width: 2
                        }
                        activeFocusOnTab: true
                        function triggerOpen() {
                            if (appWin.openWithSelectedExec === "") return;
                            if (typeof bridge !== "undefined") {
                                bridge.openWithApp(appWin.openWithTarget,
                                                   appWin.openWithSelectedExec,
                                                   appWin.openWithSelectedDesktop,
                                                   appWin.openWithSetDefault);
                            }
                            appWin.openWithDialogVisible = false;
                        }
                        Keys.onReturnPressed: triggerOpen()
                        Keys.onEnterPressed: triggerOpen()
                        Keys.onSpacePressed: triggerOpen()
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
                            onClicked: owOpenBtn.triggerOpen()
                        }
                    }
                }
            }
    }

    // ── Close-Window Guard when File Operations are Running ────────────────
    BaseModal {
        id: closeOpModal
        open: appWin.closeWhileOperatingVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: false
        closeOnEscape: true
        onCloseRequested: appWin.closeWhileOperatingVisible = false
        cardWidth: Math.min(width - 32, 420)
        cardHeight: closeOpCol.implicitHeight + 40
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.55
        initialFocusItem: stayOpenBtn

        ColumnLayout {
            id: closeOpCol
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: "File operation in progress"
                color: appWin.textPrimary
                font.family: "Inter"
                font.pixelSize: 15
                font.weight: Font.Bold
            }

            Text {
                Layout.fillWidth: true
                text: "Closing now will stop the active file transfer or archive task unless you let it finish in the background."
                color: appWin.textSecondary
                font.family: "Inter"
                font.pixelSize: 12
                lineHeight: 1.3
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8

                Rectangle {
                    id: stayOpenBtn
                    Layout.preferredHeight: 30
                    Layout.preferredWidth: cancelCloseText.implicitWidth + 24
                    radius: 7
                    color: cancelCloseMouse.containsMouse ? appWin.hoverBg : "transparent"
                    border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                    border.width: activeFocus ? 2 : 1
                    activeFocusOnTab: true
                    Keys.onReturnPressed: appWin.closeWhileOperatingVisible = false
                    Keys.onEnterPressed: appWin.closeWhileOperatingVisible = false
                    Keys.onSpacePressed: appWin.closeWhileOperatingVisible = false
                    Text {
                        id: cancelCloseText
                        anchors.centerIn: parent
                        text: "Stay Open"
                        color: appWin.textPrimary
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: cancelCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: appWin.closeWhileOperatingVisible = false
                    }
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    Layout.preferredHeight: 30
                    Layout.preferredWidth: stopCloseText.implicitWidth + 24
                    radius: 7
                    color: stopCloseMouse.containsMouse ? Qt.darker(appWin.errorColor, 1.1) : appWin.errorColor
                    border.color: activeFocus ? appWin.textPrimary : "transparent"
                    border.width: activeFocus ? 1.5 : 0
                    activeFocusOnTab: true
                    function triggerStopClose() {
                        appWin.closeWhileOperatingVisible = false;
                        if (typeof bridge !== "undefined") bridge.cancelAllOperations();
                        appWin.allowWindowClose = true;
                        appWin.close();
                    }
                    Keys.onReturnPressed: triggerStopClose()
                    Keys.onEnterPressed: triggerStopClose()
                    Keys.onSpacePressed: triggerStopClose()
                    Text {
                        id: stopCloseText
                        anchors.centerIn: parent
                        text: "Stop & Close"
                        color: "#FFFFFF"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        id: stopCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            appWin.closeWhileOperatingVisible = false;
                            if (typeof bridge !== "undefined") bridge.cancelAllOperations();
                            appWin.allowWindowClose = true;
                            appWin.close();
                        }
                    }
                }

                Rectangle {
                    id: keepRunBtn
                    Layout.preferredHeight: 30
                    Layout.preferredWidth: keepRunText.implicitWidth + 24
                    radius: 7
                    color: keepRunMouse.containsMouse ? Qt.darker(appWin.accentColor, 1.08) : appWin.accentColor
                    border.color: activeFocus ? appWin.accentBtnText : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Rectangle {
                        visible: keepRunBtn.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: 9
                        color: "transparent"; border.color: appWin.accentColor; border.width: 2
                    }
                    activeFocusOnTab: true
                    function triggerKeepRunning() {
                        appWin.closeWhileOperatingVisible = false;
                        appWin.visible = false;
                        if (typeof bridge !== "undefined") bridge.quitWhenOperationsFinish();
                    }
                    Keys.onReturnPressed: triggerKeepRunning()
                    Keys.onEnterPressed: triggerKeepRunning()
                    Keys.onSpacePressed: triggerKeepRunning()
                    Text {
                        id: keepRunText
                        anchors.centerIn: parent
                        text: "Keep Running"
                        color: appWin.accentBtnText
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        id: keepRunMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            appWin.closeWhileOperatingVisible = false;
                            appWin.visible = false;
                            if (typeof bridge !== "undefined") bridge.quitWhenOperationsFinish();
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // PHASE 2B: INTERACTIVE CONFLICT RESOLUTION MODAL DIALOG
    // =========================================================================
    BaseModal {
        id: conflictModalOverlay
        open: typeof bridge !== "undefined" && bridge.conflictDialogVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: false
        closeOnEscape: false
        cardWidth: Math.min(width - 32, 480)
        cardHeight: Math.min(height - 32, cardContent.height + 40)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.65
        initialFocusItem: skipBtn
        z: 9999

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
                                if (bridge.conflictDetails.isDir === true) {
                                    return "Replacing the existing file with this folder will permanently overwrite the file.";
                                }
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
                Rectangle {
                    implicitWidth: applyAllRow.implicitWidth + 8
                    implicitHeight: 24
                    radius: 5
                    color: "transparent"
                    activeFocusOnTab: true
                    border.color: activeFocus ? appWin.accentColor : "transparent"
                    border.width: activeFocus ? 2 : 0
                    visible: !(typeof bridge !== "undefined" && bridge.conflictDetails && Boolean(bridge.conflictDetails.isTypeMismatch))
                    Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.applyToAll = !bridge.applyToAll
                    Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.applyToAll = !bridge.applyToAll
                    Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.applyToAll = !bridge.applyToAll

                    Row {
                        id: applyAllRow
                        anchors.centerIn: parent
                        spacing: 8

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
                        }

                        Text {
                            text: "Apply to all conflicts in this operation"
                            color: appWin.textSecondary
                            font.pixelSize: 12
                            anchors.verticalCenter: parent.verticalCenter
                        }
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

                // Action Buttons Row: Cancel, Skip, Keep Both, Replace
                RowLayout {
                    width: parent.width
                    spacing: 8

                    // Cancel / Abort Operation Button (H-11)
                    Rectangle {
                        id: conflictCancelBtn
                        Layout.preferredWidth: 74
                        Layout.preferredHeight: 32
                        radius: 6
                        color: conflictCancelMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.cancelCurrentOperation()
                        Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.cancelCurrentOperation()
                        Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.cancelCurrentOperation()

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: appWin.errorColor
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: conflictCancelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.cancelCurrentOperation();
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Skip Button
                    Rectangle {
                        id: skipBtn
                        Layout.preferredWidth: 72
                        Layout.preferredHeight: 32
                        radius: 6
                        color: skipMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        Keys.onReturnPressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(0, isTM ? false : bridge.applyToAll); }
                        Keys.onEnterPressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(0, isTM ? false : bridge.applyToAll); }
                        Keys.onSpacePressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(0, isTM ? false : bridge.applyToAll); }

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
                                    const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch);
                                    bridge.resolveConflict(0, isTM ? false : bridge.applyToAll); // 0 = Skip
                                }
                            }
                        }
                    }

                    // Keep Both Button
                    Rectangle {
                        id: keepBtn
                        Layout.preferredWidth: 96
                        Layout.preferredHeight: 32
                        radius: 6
                        color: keepMouse.containsMouse ? appWin.pressBg : appWin.hoverBg
                        border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                        border.width: activeFocus ? 2 : 1
                        activeFocusOnTab: true
                        Keys.onReturnPressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(2, isTM ? false : bridge.applyToAll); }
                        Keys.onEnterPressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(2, isTM ? false : bridge.applyToAll); }
                        Keys.onSpacePressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(2, isTM ? false : bridge.applyToAll); }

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
                                    const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch);
                                    bridge.resolveConflict(2, isTM ? false : bridge.applyToAll); // 2 = KeepBoth
                                }
                            }
                        }
                    }

                    // Replace Button
                    Rectangle {
                        id: replaceBtn
                        Layout.preferredWidth: 86
                        Layout.preferredHeight: 32
                        radius: 6
                        color: appWin.accentColor
                        border.color: activeFocus ? appWin.accentBtnText : "transparent"
                        border.width: activeFocus ? 2 : 0
                        Rectangle {
                            visible: replaceBtn.activeFocus
                            anchors.fill: parent; anchors.margins: -3; radius: 8
                            color: "transparent"; border.color: appWin.accentColor; border.width: 2
                        }
                        activeFocusOnTab: true
                        opacity: replaceMouse.containsMouse ? 0.88 : 1.0
                        Keys.onReturnPressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(1, isTM ? false : bridge.applyToAll); }
                        Keys.onEnterPressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(1, isTM ? false : bridge.applyToAll); }
                        Keys.onSpacePressed: if (typeof bridge !== "undefined") { const isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch); bridge.resolveConflict(1, isTM ? false : bridge.applyToAll); }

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
                                    var isTM = Boolean(bridge.conflictDetails && bridge.conflictDetails.isTypeMismatch);
                                    bridge.resolveConflict(1, isTM ? false : bridge.applyToAll); // 1 = Replace
                                }
                            }
                        }
                    }
                }
            }
        }
}
