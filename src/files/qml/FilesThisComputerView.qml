// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesThisComputerView.qml — System Overview: Quick Folders & Storage Drives
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: computerRoot
    required property var appWin

    readonly property var drives: typeof bridge !== "undefined" ? bridge.systemDrives : []
    readonly property var folders: typeof bridge !== "undefined" ? bridge.quickFolders : []

    property bool driveMenuVisible: false
    property real driveMenuX: 0
    property real driveMenuY: 0
    property var selectedDrive: null
    property bool driveInfoVisible: false

    color: appWin.windowBg
    clip: true

    function openDriveInfo(drive) {
        if (!drive) return;
        computerRoot.selectedDrive = drive;
        computerRoot.driveMenuVisible = false;
        computerRoot.driveInfoVisible = true;
    }

    ScrollView {
        id: compScroll
        anchors.fill: parent
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        contentWidth: availableWidth
        contentHeight: compCol.implicitHeight + 40

        ColumnLayout {
            id: compCol
            x: 24
            y: 20
            width: Math.max(240, compScroll.availableWidth - 48)
            spacing: 22

            // ── Header ──────────────────────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    radius: 11
                    color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.16)
                    border.color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.35)
                    border.width: 1

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "sidebar/drive"
                        size: 24
                        color: appWin.accentColor
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        Layout.fillWidth: true
                        text: "This Computer"
                        color: appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 20
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (typeof bridge !== "undefined" ? bridge.osDisplayName : "Tinexus OS")
                              + "  •  " + computerRoot.drives.length
                              + (computerRoot.drives.length === 1 ? " drive" : " drives")
                        color: appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 88
                    Layout.preferredHeight: 30
                    radius: 7
                    color: refreshDrivesMouse.pressed ? appWin.pressBg : (refreshDrivesMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                    border.color: appWin.borderSubtle
                    border.width: 1

                    RowLayout {
                        anchors.centerIn: parent
                        spacing: 6
                        TinexusVectorIcon { name: "refresh"; size: 13; color: appWin.textSecondary }
                        Text {
                            text: "Refresh"
                            color: appWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                        }
                    }

                    MouseArea {
                        id: refreshDrivesMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.refreshSystemDrives();
                        }
                    }
                }
            }

            // ── Quick Folders ───────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.folders.length > 0

                Text {
                    text: "PERSONAL FOLDERS"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: Math.max(1, computerRoot.width >= 760 ? 3 : (computerRoot.width >= 500 ? 2 : 1))
                    columnSpacing: 10
                    rowSpacing: 10

                    Repeater {
                        model: computerRoot.folders

                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 46
                            radius: 9
                            color: qfMouse.pressed ? appWin.pressBg : (qfMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                            border.color: qfMouse.containsMouse ? appWin.accentColor : appWin.borderSubtle
                            border.width: 1
                            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 10

                                FileVectorIcon {
                                    iconKind: "sidebar"
                                    iconName: modelData.iconName || "sidebar/home"
                                    isDir: false
                                    iconSize: 18
                                    tintColor: qfMouse.containsMouse ? appWin.accentColor : appWin.textSecondary
                                    Layout.alignment: Qt.AlignVCenter
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.label || ""
                                    color: appWin.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: qfMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined" && modelData.path) {
                                        bridge.cd(modelData.path);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── Drives & Storage ────────────────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    text: "DEVICES & DRIVES"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: Math.max(1, computerRoot.width >= 760 ? 2 : 1)
                    columnSpacing: 12
                    rowSpacing: 12

                    Repeater {
                        model: computerRoot.drives

                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool isMounted: modelData.isMounted === true
                            readonly property double usedFrac: Number(modelData.usedFraction || 0.0)
                            readonly property color barColor: usedFrac >= 0.90
                                                              ? appWin.errorColor
                                                              : (usedFrac >= 0.80 ? appWin.warningColor : appWin.accentColor)

                            Layout.fillWidth: true
                            Layout.preferredHeight: 108
                            radius: 11
                            color: driveMouse.pressed ? appWin.pressBg : (driveMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                            border.color: driveMouse.containsMouse ? appWin.accentColor : appWin.borderSubtle
                            border.width: 1
                            Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                            MouseArea {
                                id: driveMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    if (mouse.button === Qt.RightButton) {
                                        computerRoot.selectedDrive = modelData;
                                        var pt = driveMouse.mapToItem(computerRoot, mouse.x, mouse.y);
                                        computerRoot.driveMenuX = pt.x;
                                        computerRoot.driveMenuY = pt.y;
                                        computerRoot.driveMenuVisible = true;
                                        return;
                                    }
                                    computerRoot.driveMenuVisible = false;
                                    if (typeof bridge === "undefined") return;
                                    if (isMounted && modelData.mountPath) {
                                        bridge.cd(modelData.mountPath);
                                    } else if (modelData.canMount === true && modelData.deviceNode) {
                                        bridge.mountDevice(modelData.deviceNode);
                                    }
                                }
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 34
                                        Layout.preferredHeight: 34
                                        radius: 8
                                        color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.08 : 0.05)

                                        TinexusVectorIcon {
                                            anchors.centerIn: parent
                                            name: modelData.iconName || "sidebar/drive"
                                            size: 18
                                            color: isMounted ? appWin.accentColor : appWin.textMuted
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.label || "Drive"
                                            color: appWin.textPrimary
                                            font.family: "Inter"
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: {
                                                var parts = [];
                                                if (modelData.fsType) parts.push(modelData.fsType);
                                                if (modelData.deviceNode) parts.push(modelData.deviceNode);
                                                return parts.join("  •  ");
                                            }
                                            color: appWin.textMuted
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    // Mount button for unmounted removable drives
                                    Rectangle {
                                        visible: modelData.canMount === true
                                        Layout.preferredWidth: 66
                                        Layout.preferredHeight: 26
                                        radius: 6
                                        color: appWin.accentColor

                                        Text {
                                            anchors.centerIn: parent
                                            text: "Mount"
                                            color: appWin.accentBtnText
                                            font.family: "Inter"
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true;
                                                if (typeof bridge !== "undefined" && modelData.deviceNode) {
                                                    bridge.mountDevice(modelData.deviceNode);
                                                }
                                            }
                                        }
                                    }

                                    // Eject button for removable mounted drives
                                    Rectangle {
                                        visible: modelData.canEject === true
                                        Layout.preferredWidth: 28
                                        Layout.preferredHeight: 28
                                        radius: 6
                                        color: ejMouse.containsMouse ? appWin.pressBg : "transparent"
                                        ToolTip.visible: ejMouse.containsMouse
                                        ToolTip.text: "Safely Eject"
                                        ToolTip.delay: 300

                                        TinexusVectorIcon {
                                            anchors.centerIn: parent
                                            name: "eject"
                                            size: 14
                                            color: ejMouse.containsMouse ? appWin.textPrimary : appWin.textSecondary
                                        }

                                        MouseArea {
                                            id: ejMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true;
                                                if (typeof bridge !== "undefined") {
                                                    bridge.ejectDevice(modelData.mountPath || "", modelData.deviceNode || "");
                                                }
                                            }
                                        }
                                    }
                                }

                                // Storage usage bar (mounted drives with valid total bytes)
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 6
                                    radius: 3
                                    visible: isMounted && Number(modelData.totalBytes || 0) > 0
                                    color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.12 : 0.10)
                                    clip: true

                                    Rectangle {
                                        width: Math.max(4, Math.round(parent.width * usedFrac))
                                        height: parent.height
                                        radius: 3
                                        color: barColor
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: {
                                        if (!isMounted) {
                                            return modelData.totalStr ? ("Not mounted  •  " + modelData.totalStr) : "Not mounted";
                                        }
                                        if (modelData.freeStr && modelData.totalStr) {
                                            return modelData.freeStr + " free of " + modelData.totalStr;
                                        }
                                        return modelData.mountPath || "";
                                    }
                                    color: appWin.textSecondary
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    radius: 10
                    visible: computerRoot.drives.length === 0
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "No storage devices detected."
                        color: appWin.textMuted
                        font.family: "Inter"
                        font.pixelSize: 12
                    }
                }
            }
        }
    }

    // ── Right-Click Context Menu on Drive Cards ─────────────────────
    TinexusContextMenu {
        id: driveCtxMenu
        menuOpen: computerRoot.driveMenuVisible
        anchorX: computerRoot.driveMenuX
        anchorY: computerRoot.driveMenuY
        darkMode: appWin.isDark
        accentColor: appWin.accentColor
        accentBtnText: appWin.accentBtnText
        compositorBlurActive: false
        showFooter: false
        onCloseRequested: computerRoot.driveMenuVisible = false

        iconDelegate: Component {
            TinexusVectorIcon {
                property string iconName: ""
                property color iconColor: appWin.textSecondary
                property real iconSize: 14
                name: iconName
                size: iconSize
                color: iconColor
            }
        }

        items: {
            var d = computerRoot.selectedDrive;
            if (!d) return [];
            var list = [];
            if (d.isMounted === true && d.mountPath) {
                list.push({ id: "open", label: "Open", icon: "actions/open", bold: true });
            }
            if (d.canMount === true && d.deviceNode) {
                list.push({ id: "mount", label: "Mount", icon: "actions/mount", bold: true });
            }
            if (d.canEject === true) {
                list.push({ id: "eject", label: "Safely Eject", icon: "eject" });
            }
            if (list.length > 0) list.push({ separator: true });
            list.push({ id: "getInfo", label: "Get Info", icon: "actions/info" });
            return list;
        }

        onItemTriggered: function(itemId) {
            var d = computerRoot.selectedDrive;
            if (!d) return;
            if (itemId === "open" && typeof bridge !== "undefined" && d.mountPath) {
                bridge.cd(d.mountPath);
            } else if (itemId === "mount" && typeof bridge !== "undefined" && d.deviceNode) {
                bridge.mountDevice(d.deviceNode);
            } else if (itemId === "eject" && typeof bridge !== "undefined") {
                bridge.ejectDevice(d.mountPath || "", d.deviceNode || "");
            } else if (itemId === "getInfo") {
                computerRoot.openDriveInfo(d);
            }
        }
    }

    // ── Drive Get Info Modal ────────────────────────────────────────
    BaseModal {
        id: driveInfoModal
        open: computerRoot.driveInfoVisible
        darkMode: appWin.isDark
        closeOnBackdropClick: true
        closeOnEscape: true
        cardWidth: Math.min(width - 32, 360)
        cardHeight: Math.min(height - 32, driveInfoCol.implicitHeight + 36)
        cardRadius: 12
        cardColor: appWin.modalBg
        cardBorderColor: appWin.borderSubtle
        scrimOpacity: 0.6
        initialFocusItem: closeDriveInfoBtn
        onCloseRequested: computerRoot.driveInfoVisible = false

        readonly property var d: computerRoot.selectedDrive
        readonly property double usedFrac: d ? Number(d.usedFraction || 0.0) : 0.0
        readonly property color barColor: usedFrac >= 0.90
                                          ? appWin.errorColor
                                          : (usedFrac >= 0.80 ? appWin.warningColor : appWin.accentColor)

        ColumnLayout {
            id: driveInfoCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    radius: 10
                    color: Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.16)

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: (driveInfoModal.d && driveInfoModal.d.iconName) ? driveInfoModal.d.iconName : "sidebar/drive"
                        size: 22
                        color: appWin.accentColor
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        Layout.fillWidth: true
                        text: (driveInfoModal.d && driveInfoModal.d.label) ? driveInfoModal.d.label : "Drive"
                        color: appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 15
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (driveInfoModal.d && driveInfoModal.d.isSystem)
                              ? "System Drive"
                              : ((driveInfoModal.d && driveInfoModal.d.isRemovable) ? "Removable Storage" : "Local Storage")
                        color: appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: appWin.borderSubtle }

            // Capacity bar
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                visible: Boolean(driveInfoModal.d && driveInfoModal.d.isMounted && Number(driveInfoModal.d.totalBytes || 0) > 0)

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 8
                    radius: 4
                    color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.12 : 0.10)
                    clip: true

                    Rectangle {
                        width: Math.max(4, Math.round(parent.width * driveInfoModal.usedFrac))
                        height: parent.height
                        radius: 4
                        color: driveInfoModal.barColor
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: (driveInfoModal.d && driveInfoModal.d.usedStr) ? (driveInfoModal.d.usedStr + " used") : ""
                        color: appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: (driveInfoModal.d && driveInfoModal.d.freeStr) ? (driveInfoModal.d.freeStr + " free") : ""
                        color: appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 11
                    }
                }
            }

            // Metadata rows
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 14
                rowSpacing: 6

                Text { text: "Device"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: (driveInfoModal.d && driveInfoModal.d.deviceNode) ? driveInfoModal.d.deviceNode : "—"
                    color: appWin.textPrimary; font.family: "Monospace"; font.pixelSize: 11; elide: Text.ElideMiddle
                }

                Text { text: "Mount Point"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: (driveInfoModal.d && driveInfoModal.d.mountPath) ? driveInfoModal.d.mountPath : "Not mounted"
                    color: appWin.textPrimary; font.family: "Monospace"; font.pixelSize: 11; elide: Text.ElideMiddle
                }

                Text { text: "File System"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: (driveInfoModal.d && driveInfoModal.d.fsType) ? driveInfoModal.d.fsType : "—"
                    color: appWin.textPrimary; font.family: "Inter"; font.pixelSize: 11
                }

                Text { text: "Capacity"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: (driveInfoModal.d && driveInfoModal.d.totalStr) ? driveInfoModal.d.totalStr : "—"
                    color: appWin.textPrimary; font.family: "Inter"; font.pixelSize: 11
                }

                Text { text: "Access"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: !driveInfoModal.d ? "—"
                          : (!driveInfoModal.d.isMounted ? "Unmounted"
                             : (driveInfoModal.d.isReadOnly ? "Read-only" : "Read-write"))
                    color: appWin.textPrimary; font.family: "Inter"; font.pixelSize: 11
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }

                Rectangle {
                    id: closeDriveInfoBtn
                    Layout.preferredWidth: 74
                    Layout.preferredHeight: 28
                    radius: 6
                    color: appWin.accentColor
                    border.color: activeFocus ? appWin.accentBtnText : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Rectangle {
                        visible: closeDriveInfoBtn.activeFocus
                        anchors.fill: parent; anchors.margins: -3; radius: 8
                        color: "transparent"; border.color: appWin.accentColor; border.width: 2
                    }
                    activeFocusOnTab: true
                    Keys.onReturnPressed: computerRoot.driveInfoVisible = false
                    Keys.onEnterPressed: computerRoot.driveInfoVisible = false
                    Keys.onSpacePressed: computerRoot.driveInfoVisible = false

                    Text {
                        anchors.centerIn: parent
                        text: "Done"
                        color: appWin.accentBtnText
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: computerRoot.driveInfoVisible = false
                    }
                }
            }
        }
    }
}
