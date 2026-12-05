// ============================================================================
// FilesContextMenu.qml — Right-Click Context Menu Modal & Color Tags Row
// ============================================================================
import QtQuick

Item {
    id: ctxRoot
    required property var appWin
    anchors.fill: parent
    z: 219

    // Backdrop click catcher
    MouseArea {
        id: contextMenuBackdrop
        anchors.fill: parent
        visible: appWin.contextMenuVisible
        enabled: appWin.contextMenuVisible
        acceptedButtons: Qt.AllButtons
        z: 219
        onPressed: appWin.contextMenuVisible = false
    }

    Rectangle {
        id: contextMenu
        opacity: appWin.contextMenuVisible ? 1.0 : 0.0
        scale: appWin.contextMenuVisible ? 1.0 : 0.96
        transformOrigin: Item.TopLeft
        visible: opacity > 0.01 || appWin.contextMenuVisible
        x: Math.max(8, Math.min(appWin.width - width - 8, appWin.contextMenuX))
        y: Math.max(8, Math.min(appWin.height - height - 8, appWin.contextMenuY))
        width: 210
        height: ctxCol.implicitHeight + 10
        radius: 8
        color: appWin.menuBg
        border.color: appWin.borderSubtle
        border.width: 1
        z: 220
        Behavior on opacity { NumberAnimation { duration: appWin.contextMenuVisible ? 130 : 95; easing.type: appWin.contextMenuVisible ? Easing.OutCubic : Easing.InCubic } }
        Behavior on scale { NumberAnimation { duration: appWin.contextMenuVisible ? 140 : 95; easing.type: appWin.contextMenuVisible ? Easing.OutCubic : Easing.InCubic } }

        readonly property bool inTrash: typeof bridge !== "undefined" && bridge.isInTrash

        // Absorb clicks on menu padding/spacing/dividers so they never bleed through
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
        }

        Column {
            id: ctxCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 4
            spacing: 2

            // Background Actions
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                color: bgNewFMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "New Folder"; color: bgNewFMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgNewFMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; appWin.newFolderDialogVisible = true; }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                color: bgNewDocMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "New Document"; color: bgNewDocMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgNewDocMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") bridge.createNewFile("Untitled.txt");
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: appWin.contextMenuIsBg && !contextMenu.inTrash
                color: bgPasteMouse.containsMouse ? appWin.accentColor : "transparent"
                opacity: (typeof bridge !== "undefined" && bridge.hasClipboard) ? 1.0 : 0.4
                Text { text: "Paste"; color: bgPasteMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgPasteMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    enabled: typeof bridge !== "undefined" && bridge.hasClipboard
                    onClicked: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.pasteItem(); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: appWin.contextMenuIsBg && contextMenu.inTrash && (typeof bridge !== "undefined" && bridge.itemCount > 0)
                color: bgEmptyTrashMouse.containsMouse ? appWin.errorColor : "transparent"
                Text { text: "Empty Trash"; color: bgEmptyTrashMouse.containsMouse ? "#FFFFFF" : appWin.errorColor; font.pixelSize: 12; font.bold: true; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgEmptyTrashMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; appWin.requestEmptyTrash(); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: appWin.contextMenuIsBg
                color: bgRefMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Refresh"; color: bgRefMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: bgRefMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.refresh(); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: (appWin.contextMenuIsBg || appWin.contextMenuIsDir) && !contextMenu.inTrash
                color: termMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Open in Terminal"; color: termMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: termMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openInTerminal(appWin.contextMenuTarget); }
                }
            }

            // Item Specific Actions
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && contextMenu.inTrash
                color: itmRestoreMouse.containsMouse ? appWin.successColor : "transparent"
                Text { text: "Restore from Trash"; color: itmRestoreMouse.containsMouse ? "#FFFFFF" : appWin.successColor; font.pixelSize: 12; font.bold: true; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmRestoreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.restoreItem(appWin.contextMenuTarget); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                color: itmOpenMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Open"; color: itmOpenMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; font.bold: true; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmOpenMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.openItem(appWin.contextMenuTarget, appWin.contextMenuIsDir); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !appWin.contextMenuIsDir && (typeof bridge === "undefined" || bridge.selectedCount <= 1)
                color: itmOpenWithMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Open With..."; color: itmOpenWithMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmOpenWithMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        var t = appWin.contextMenuTarget;
                        appWin.contextMenuVisible = false;
                        appWin.openOpenWithDialog(t);
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && !appWin.contextMenuIsDir && typeof bridge !== "undefined" && bridge.selectedCount <= 1 && bridge.isArchiveFile(appWin.contextMenuTarget)
                color: itmExtractMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Extract Here"; color: itmExtractMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmExtractMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { appWin.contextMenuVisible = false; if (typeof bridge !== "undefined") bridge.extractArchive(appWin.contextMenuTarget); }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                color: itmCompressMouse.containsMouse ? appWin.accentColor : "transparent"
                Text {
                    text: typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Compress (" + bridge.selectedCount + " items) to .zip") : "Compress to .zip"
                    color: itmCompressMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10
                }
                MouseArea {
                    id: itmCompressMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (bridge.selectedCount > 1) {
                                bridge.compressToZip(bridge.selectedPaths);
                            } else {
                                bridge.compressItem(appWin.contextMenuTarget);
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg
                color: itmQuickLookMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Quick Look (Space)"; color: itmQuickLookMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmQuickLookMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") bridge.selectItem(appWin.contextMenuTarget);
                        appWin.openQuickLook(appWin.contextMenuTarget);
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg
                color: itmGetInfoMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Get Info"; color: itmGetInfoMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmGetInfoMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") bridge.selectItem(appWin.contextMenuTarget);
                        appWin.openGetInfo(appWin.contextMenuTarget);
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                color: itmCopyMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Copy (" + bridge.selectedCount + " items)") : "Copy"; color: itmCopyMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmCopyMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (bridge.selectedCount > 1) {
                                bridge.copySelected();
                            } else {
                                bridge.copyItem(appWin.contextMenuTarget);
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash
                color: itmCutMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Cut (" + bridge.selectedCount + " items)") : "Cut"; color: itmCutMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmCutMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (bridge.selectedCount > 1) {
                                bridge.cutSelected();
                            } else {
                                bridge.cutItem(appWin.contextMenuTarget);
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg && !contextMenu.inTrash && (typeof bridge === "undefined" || bridge.selectedCount <= 1)
                color: itmRenMouse.containsMouse ? appWin.accentColor : "transparent"
                Text { text: "Rename..."; color: itmRenMouse.containsMouse ? appWin.accentBtnText : appWin.textPrimary; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10 }
                MouseArea {
                    id: itmRenMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        appWin.renameTarget = appWin.contextMenuTarget;
                        appWin.renameDialogVisible = true;
                    }
                }
            }
            Rectangle {
                width: parent.width; height: 26; radius: 5
                visible: !appWin.contextMenuIsBg
                color: itmDelMouse.containsMouse ? appWin.errorColor : "transparent"
                Text {
                    text: contextMenu.inTrash
                          ? (typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Delete " + bridge.selectedCount + " items Permanently") : "Delete Permanently")
                          : (typeof bridge !== "undefined" && bridge.selectedCount > 1 ? ("Move " + bridge.selectedCount + " items to Trash") : "Move to Trash")
                    color: itmDelMouse.containsMouse ? "#FFFFFF" : appWin.errorColor; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter; anchors.left: parent.left; anchors.leftMargin: 10
                }
                MouseArea {
                    id: itmDelMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        appWin.contextMenuVisible = false;
                        if (typeof bridge !== "undefined") {
                            if (contextMenu.inTrash) {
                                if (bridge.selectedCount > 1) {
                                    appWin.requestPermanentDeleteSelected();
                                } else {
                                    appWin.requestPermanentDeleteSingle(appWin.contextMenuTarget);
                                }
                            } else {
                                if (bridge.selectedCount > 1) {
                                    bridge.deleteSelected();
                                } else {
                                    bridge.deleteItem(appWin.contextMenuTarget);
                                }
                            }
                        }
                    }
                }
            }

            // Color Tags Divider & Row — Phase 1: actually calls setTagOnItem
            Rectangle {
                width: parent.width - 12; height: 1
                anchors.horizontalCenter: parent.horizontalCenter
                color: appWin.borderSubtle
                visible: !appWin.contextMenuIsBg
            }

            // Tag names must match TagManager::S_TAGS order exactly
            property var _tagNames: ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                visible: !appWin.contextMenuIsBg
                height: 28

                Repeater {
                    model: ["#FF453A", "#FF9F0A", "#FFD60A", "#30D158", "#0A84FF", "#BF5AF2", "#8E8E93"]
                    delegate: Rectangle {
                        width: 16; height: 16; radius: 8
                        color: modelData
                        anchors.verticalCenter: parent.verticalCenter

                        // Check if this tag is currently applied to target
                        // Uses bridge.getTagForItem() here because contextMenuTarget is not a model item.
                        // bridge.tagRevision in the binding forces re-eval after tag change.
                        readonly property bool isApplied: {
                            if (typeof bridge === "undefined" || appWin.contextMenuTarget === "") return false
                            void(bridge.tagRevision) // reactivity dependency
                            var tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]
                            return bridge.getTagForItem(appWin.contextMenuTarget) === tagNames[index]
                        }

                        border.color: isApplied ? appWin.textPrimary : (tagMouse.containsMouse ? appWin.textSecondary : "transparent")
                        border.width: isApplied ? 2 : 1.5

                        TinexusVectorIcon {
                            visible: isApplied
                            anchors.centerIn: parent
                            name: "check"
                            size: 9
                            color: "#FFFFFF"
                        }

                        MouseArea {
                            id: tagMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    var tagNames = ["Red", "Orange", "Yellow", "Green", "Blue", "Purple", "Gray"]
                                    var tagName = tagNames[index]
                                    if (bridge.selectedCount > 1) {
                                        bridge.setTagOnSelected(tagName);
                                    } else if (appWin.contextMenuTarget !== "") {
                                        var current = bridge.getTagForItem(appWin.contextMenuTarget)
                                        if (current === tagName) {
                                            bridge.setTagOnItem(appWin.contextMenuTarget, "")
                                        } else {
                                            bridge.setTagOnItem(appWin.contextMenuTarget, tagName)
                                        }
                                    }
                                }
                                appWin.contextMenuVisible = false
                            }
                        }
                    }
                }
            }
        }
    }
}
