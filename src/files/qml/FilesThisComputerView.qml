// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesThisComputerView.qml — System Overview: Quick Folders & Storage Drives
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: computerRoot
    required property var appWin

    readonly property var drives: typeof bridge !== "undefined" ? bridge.systemDrives : []
    readonly property var folders: typeof bridge !== "undefined" ? bridge.quickFolders : []
    readonly property int gridCols: computerRoot.width >= 820 ? 3 : (computerRoot.width >= 520 ? 2 : 1)

    color: appWin.windowBg
    clip: true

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

                Flow {
                    Layout.fillWidth: true
                    spacing: 10

                    Repeater {
                        model: computerRoot.folders

                        delegate: Rectangle {
                            required property var modelData
                            width: Math.max(132, Math.floor((compCol.width - 20) / Math.min(3, Math.max(1, computerRoot.gridCols))))
                            height: 46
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
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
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
}
