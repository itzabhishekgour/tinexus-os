// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesThisComputerView.qml — System Overview: Quick Folders, Drives, Recent & System Info
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: computerRoot
    required property var appWin

    readonly property var allDrives: typeof bridge !== "undefined" ? bridge.systemDrives : []
    readonly property var folders: typeof bridge !== "undefined" ? bridge.quickFolders : []
    readonly property var sysInfo: typeof bridge !== "undefined" ? bridge.systemInfo : ({})
    readonly property var recentFiles: typeof bridge !== "undefined" ? bridge.recentFiles : []
    readonly property bool isLoadingInfo: typeof bridge !== "undefined" ? bridge.isLoadingThisComputer : false
    readonly property string tinexusLogoUrl: (typeof bridge !== "undefined" && bridge.logoUrl) ? bridge.logoUrl : ""

    function isRootSystemDrive(d) {
        return Boolean(d && d.isMounted === true && String(d.mountPath || "") === "/");
    }

    property string sortMode: "name" // "name" | "free" | "capacity"
    property bool sortMenuOpen: false
    property real sortMenuX: 0
    property real sortMenuY: 0
    property bool quickAccessExpanded: true

    function toggleSortMenu() {
        if (sortMenuOpen) {
            sortMenuOpen = false;
            return;
        }
        driveMenuVisible = false;
        recentMenuVisible = false;
        var pt = sortBtn.mapToItem(computerRoot, sortBtn.width - 146, sortBtn.height + 4);
        sortMenuX = Math.max(8, Math.min(computerRoot.width - 154, pt.x));
        sortMenuY = Math.max(8, Math.min(computerRoot.height - 110, pt.y));
        sortMenuOpen = true;
    }

    readonly property var internalDrives: sortDriveList(filterDrives("internal"))
    readonly property var removableDrives: sortDriveList(filterDrives("removable"))
    readonly property var networkDrives: sortDriveList(filterDrives("network"))

    readonly property bool hasSysInfo: Boolean(
        sysInfo && (sysInfo.hostname || sysInfo.osName || sysInfo.cpu || sysInfo.memorySummary)
    )

    property bool driveMenuVisible: false
    property real driveMenuX: 0
    property real driveMenuY: 0
    property var selectedDrive: null
    property bool driveInfoVisible: false

    property bool recentMenuVisible: false
    property real recentMenuX: 0
    property real recentMenuY: 0
    property var selectedRecent: null

    color: appWin.windowBg
    clip: true

    Component.onCompleted: {
        if (typeof bridge !== "undefined") {
            bridge.refreshThisComputerAsync();
        }
    }

    function isNetworkDrive(d) {
        if (!d) return false;
        var fs = String(d.fsType || "").toUpperCase();
        var mp = String(d.mountPath || "");
        if (fs === "GVFS" || fs === "MTP" || fs === "SMB" || fs === "CIFS" ||
            fs === "NFS" || fs === "NFS4" || fs === "SSHFS" || fs === "FTP" || fs === "SFTP" || fs === "WEBDAV") {
            return true;
        }
        return mp.indexOf("/gvfs/") >= 0;
    }

    function filterDrives(bucket) {
        var src = computerRoot.allDrives || [];
        var out = [];
        for (var i = 0; i < src.length; ++i) {
            var d = src[i];
            if (!d) continue;
            var net = isNetworkDrive(d);
            var rem = !net && (d.isRemovable === true || d.isMounted !== true || d.canMount === true || d.canEject === true);
            if (bucket === "network" && net) out.push(d);
            else if (bucket === "removable" && rem) out.push(d);
            else if (bucket === "internal" && !net && !rem) out.push(d);
        }
        return out;
    }

    function sortDriveList(list) {
        var arr = (list || []).slice();
        var mode = computerRoot.sortMode;
        arr.sort(function(a, b) {
            if (mode === "free") {
                var fa = Number(a.freeBytes || 0);
                var fb = Number(b.freeBytes || 0);
                if (fb !== fa) return fb - fa;
            } else if (mode === "capacity") {
                var ta = Number(a.totalBytes || 0);
                var tb = Number(b.totalBytes || 0);
                if (tb !== ta) return tb - ta;
            }
            var la = String(a.label || "").toLowerCase();
            var lb = String(b.label || "").toLowerCase();
            if (la < lb) return -1;
            if (la > lb) return 1;
            return 0;
        });
        return arr;
    }

    function sortModeLabel() {
        if (sortMode === "free") return "Free Space";
        if (sortMode === "capacity") return "Capacity";
        return "Name";
    }

    function openDriveInfo(drive) {
        if (!drive) return;
        computerRoot.selectedDrive = drive;
        computerRoot.driveMenuVisible = false;
        computerRoot.driveInfoVisible = true;
    }

    function showDriveMenuFor(drive, item, lx, ly) {
        computerRoot.selectedDrive = drive;
        computerRoot.sortMenuOpen = false;
        computerRoot.recentMenuVisible = false;
        var pt = item.mapToItem(computerRoot, lx, ly);
        computerRoot.driveMenuX = pt.x;
        computerRoot.driveMenuY = pt.y;
        computerRoot.driveMenuVisible = true;
    }

    // Note: sort dropdown + its dismiss backdrop are placed at the bottom of
    // computerRoot (outside compScroll) so they always stack above Quick Access/Drives.

    ScrollView {
        id: compScroll
        anchors.fill: parent
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        contentWidth: availableWidth
        contentHeight: compCol.implicitHeight + 44

        ColumnLayout {
            id: compCol
            x: 24
            y: 20
            width: Math.max(240, compScroll.availableWidth - 48)
            spacing: 22

            // ── Header ──────────────────────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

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
                        textFormat: Text.PlainText
                        text: {
                            var parts = [];
                            var osLabel = (sysInfo && sysInfo.osName) ? sysInfo.osName : (typeof bridge !== "undefined" ? bridge.osDisplayName : "Tinexus OS");
                            parts.push(osLabel);
                            if (sysInfo && sysInfo.hostname) parts.push(sysInfo.hostname);
                            parts.push(computerRoot.allDrives.length + (computerRoot.allDrives.length === 1 ? " drive" : " drives"));
                            return parts.join("  •  ");
                        }
                        color: appWin.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }

                // Sort selector
                Item {
                    id: sortBtnWrapper
                    Layout.preferredWidth: sortBtn.implicitWidth
                    Layout.preferredHeight: 30
                    z: 50

                    Rectangle {
                        id: sortBtn
                        objectName: "thisComputerSortBtn"
                        implicitWidth: sortBtnRow.implicitWidth + 20
                        height: 30
                        radius: 7
                        activeFocusOnTab: true
                        color: sortBtnMouse.pressed ? appWin.pressBg : (sortBtnMouse.containsMouse || computerRoot.sortMenuOpen ? appWin.hoverBg : appWin.inputBg)
                        border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                        border.width: activeFocus ? 2 : 1
                        Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }

                        Keys.onReturnPressed: computerRoot.sortMenuOpen = !computerRoot.sortMenuOpen
                        Keys.onEnterPressed: computerRoot.sortMenuOpen = !computerRoot.sortMenuOpen
                        Keys.onSpacePressed: computerRoot.sortMenuOpen = !computerRoot.sortMenuOpen
                        Keys.onEscapePressed: if (computerRoot.sortMenuOpen) computerRoot.sortMenuOpen = false

                        RowLayout {
                            id: sortBtnRow
                            anchors.centerIn: parent
                            spacing: 6
                            TinexusVectorIcon { name: "sort"; size: 13; color: appWin.textSecondary }
                            Text {
                                text: "Sort: " + computerRoot.sortModeLabel()
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                            }
                        }

                        MouseArea {
                            id: sortBtnMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: computerRoot.toggleSortMenu()
                        }
                    }
                }

                // Refresh button
                Rectangle {
                    id: refreshBtn
                    objectName: "thisComputerRefreshBtn"
                    Layout.preferredWidth: 88
                    Layout.preferredHeight: 30
                    radius: 7
                    activeFocusOnTab: true
                    color: refreshDrivesMouse.pressed ? appWin.pressBg : (refreshDrivesMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                    border.color: activeFocus ? appWin.accentColor : appWin.borderSubtle
                    border.width: activeFocus ? 2 : 1
                    Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }

                    Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.refreshSystemDrives()
                    Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.refreshSystemDrives()
                    Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.refreshSystemDrives()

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

            // ── Quick Access (collapsible) ──────────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.folders.length > 0
                objectName: "thisComputerQuickAccessSection"

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        implicitWidth: qaHeaderRow.implicitWidth + 6
                        implicitHeight: 22
                        Layout.leftMargin: -3
                        radius: 5
                        activeFocusOnTab: true
                        color: qaHeaderMouse.containsMouse ? appWin.hoverBg : "transparent"
                        border.color: activeFocus ? appWin.accentColor : "transparent"
                        border.width: activeFocus ? 2 : 0
                        Keys.onReturnPressed: computerRoot.quickAccessExpanded = !computerRoot.quickAccessExpanded
                        Keys.onEnterPressed: computerRoot.quickAccessExpanded = !computerRoot.quickAccessExpanded
                        Keys.onSpacePressed: computerRoot.quickAccessExpanded = !computerRoot.quickAccessExpanded

                        RowLayout {
                            id: qaHeaderRow
                            anchors.centerIn: parent
                            spacing: 4
                            TinexusVectorIcon {
                                name: computerRoot.quickAccessExpanded ? "chevron-down" : "chevron-right-small"
                                size: 11
                                color: appWin.textMuted
                            }
                            Text {
                                text: "QUICK ACCESS"
                                color: appWin.textMuted
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }
                        }

                        MouseArea {
                            id: qaHeaderMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: computerRoot.quickAccessExpanded = !computerRoot.quickAccessExpanded
                        }
                    }

                    Item { Layout.fillWidth: true }
                }

                GridLayout {
                    Layout.fillWidth: true
                    visible: computerRoot.quickAccessExpanded
                    columns: Math.max(1, computerRoot.width >= 760 ? 3 : (computerRoot.width >= 500 ? 2 : 1))
                    columnSpacing: 10
                    rowSpacing: 10

                    Repeater {
                        model: computerRoot.folders

                        delegate: Rectangle {
                            id: qfCard
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 46
                            radius: 9
                            activeFocusOnTab: true
                            color: qfMouse.pressed ? appWin.pressBg : (qfMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                            border.color: activeFocus || qfMouse.containsMouse ? appWin.accentColor : appWin.borderSubtle
                            border.width: activeFocus ? 2 : 1
                            Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }

                            Keys.onReturnPressed: if (typeof bridge !== "undefined" && modelData.path) bridge.cd(modelData.path)
                            Keys.onEnterPressed: if (typeof bridge !== "undefined" && modelData.path) bridge.cd(modelData.path)
                            Keys.onSpacePressed: if (typeof bridge !== "undefined" && modelData.path) bridge.cd(modelData.path)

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
                                    tintColor: qfMouse.containsMouse || qfCard.activeFocus ? appWin.accentColor : appWin.textSecondary
                                    Layout.alignment: Qt.AlignVCenter
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.label || ""
                                    textFormat: Text.PlainText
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

            // ── Reusable Drive Card Component ───────────────────────
            Component {
                id: driveCardComponent

                Rectangle {
                    id: driveCard
                    required property var modelData
                    readonly property bool isMounted: modelData.isMounted === true
                    readonly property double usedFrac: Math.max(0.0, Math.min(1.0, Number(modelData.usedFraction || 0.0)))
                    readonly property int usedPct: Math.round(usedFrac * 100)
                    readonly property color barColor: usedFrac >= 0.90
                                                      ? appWin.errorColor
                                                      : (usedFrac >= 0.80 ? appWin.warningColor : appWin.accentColor)

                    Layout.fillWidth: true
                    Layout.preferredHeight: 114
                    radius: 11
                    activeFocusOnTab: true
                    color: driveMouse.pressed ? appWin.pressBg : (driveMouse.containsMouse ? appWin.hoverBg : appWin.inputBg)
                    border.color: activeFocus || driveMouse.containsMouse ? appWin.accentColor : appWin.borderSubtle
                    border.width: activeFocus ? 2 : 1
                    Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }

                    function activateDrive() {
                        computerRoot.driveMenuVisible = false;
                        if (typeof bridge === "undefined") return;
                        if (driveCard.isMounted && driveCard.modelData.mountPath) {
                            bridge.cd(driveCard.modelData.mountPath);
                        } else if (driveCard.modelData.canMount === true && driveCard.modelData.deviceNode) {
                            bridge.mountDevice(driveCard.modelData.deviceNode);
                        }
                    }

                    Keys.onReturnPressed: activateDrive()
                    Keys.onEnterPressed: activateDrive()
                    Keys.onSpacePressed: activateDrive()
                    Keys.onMenuPressed: computerRoot.showDriveMenuFor(driveCard.modelData, driveCard, driveCard.width * 0.5, driveCard.height * 0.5)
                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true;
                            computerRoot.showDriveMenuFor(driveCard.modelData, driveCard, driveCard.width * 0.5, driveCard.height * 0.5);
                        }
                    }

                    MouseArea {
                        id: driveMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: function(mouse) {
                            if (mouse.button === Qt.RightButton) {
                                computerRoot.showDriveMenuFor(driveCard.modelData, driveMouse, mouse.x, mouse.y);
                                return;
                            }
                            driveCard.activateDrive();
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

                                Image {
                                    id: driveSysLogo
                                    objectName: "systemDriveLogo"
                                    anchors.centerIn: parent
                                    width: 24
                                    height: 24
                                    readonly property bool showLogo: computerRoot.isRootSystemDrive(driveCard.modelData) &&
                                                                     computerRoot.tinexusLogoUrl.length > 0
                                    visible: showLogo && status !== Image.Error
                                    source: showLogo ? computerRoot.tinexusLogoUrl : ""
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                    mipmap: true
                                    asynchronous: false
                                    sourceSize: Qt.size(
                                        Math.max(48, Math.ceil(width * (Screen.devicePixelRatio || 1))),
                                        Math.max(48, Math.ceil(height * (Screen.devicePixelRatio || 1)))
                                    )
                                }

                                TinexusVectorIcon {
                                    anchors.centerIn: parent
                                    visible: !driveSysLogo.visible
                                    name: driveCard.modelData.iconName || "sidebar/drive"
                                    size: 18
                                    color: driveCard.isMounted ? appWin.accentColor : appWin.textMuted
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1

                                Text {
                                    Layout.fillWidth: true
                                    text: driveCard.modelData.label || "Drive"
                                    textFormat: Text.PlainText
                                    color: appWin.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: {
                                        var parts = [];
                                        if (driveCard.modelData.fsType) parts.push(driveCard.modelData.fsType);
                                        if (driveCard.modelData.deviceNode) parts.push(driveCard.modelData.deviceNode);
                                        return parts.join("  •  ");
                                    }
                                    color: appWin.textMuted
                                    font.family: "Inter"
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                }
                            }

                            Rectangle {
                                visible: driveCard.modelData.canMount === true
                                Layout.preferredWidth: 66
                                Layout.preferredHeight: 26
                                radius: 6
                                activeFocusOnTab: true
                                color: appWin.accentColor
                                border.color: activeFocus ? appWin.accentBtnText : "transparent"
                                border.width: activeFocus ? 2 : 0
                                Keys.onReturnPressed: if (typeof bridge !== "undefined" && driveCard.modelData.deviceNode) bridge.mountDevice(driveCard.modelData.deviceNode)
                                Keys.onEnterPressed: if (typeof bridge !== "undefined" && driveCard.modelData.deviceNode) bridge.mountDevice(driveCard.modelData.deviceNode)
                                Keys.onSpacePressed: if (typeof bridge !== "undefined" && driveCard.modelData.deviceNode) bridge.mountDevice(driveCard.modelData.deviceNode)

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
                                        if (typeof bridge !== "undefined" && driveCard.modelData.deviceNode) {
                                            bridge.mountDevice(driveCard.modelData.deviceNode);
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                visible: driveCard.modelData.canEject === true
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                radius: 6
                                activeFocusOnTab: true
                                color: ejMouse.containsMouse ? appWin.pressBg : "transparent"
                                border.color: activeFocus ? appWin.accentColor : "transparent"
                                border.width: activeFocus ? 2 : 0
                                TinexusToolTip {
                                    darkMode: appWin.isDark
                                    visible: ejMouse.containsMouse
                                    text: "Safely Eject"
                                    delay: 300
                                }
                                Keys.onReturnPressed: if (typeof bridge !== "undefined") bridge.ejectDevice(driveCard.modelData.mountPath || "", driveCard.modelData.deviceNode || "")
                                Keys.onEnterPressed: if (typeof bridge !== "undefined") bridge.ejectDevice(driveCard.modelData.mountPath || "", driveCard.modelData.deviceNode || "")
                                Keys.onSpacePressed: if (typeof bridge !== "undefined") bridge.ejectDevice(driveCard.modelData.mountPath || "", driveCard.modelData.deviceNode || "")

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
                                            bridge.ejectDevice(driveCard.modelData.mountPath || "", driveCard.modelData.deviceNode || "");
                                        }
                                    }
                                }
                            }
                        }

                        // Storage usage bar
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 6
                            radius: 3
                            visible: driveCard.isMounted && Number(driveCard.modelData.totalBytes || 0) > 0
                            color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.12 : 0.10)
                            clip: true

                            Rectangle {
                                width: Math.max(4, Math.round(parent.width * driveCard.usedFrac))
                                height: parent.height
                                radius: 3
                                color: driveCard.barColor
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: {
                                    var d = driveCard.modelData;
                                    if (!driveCard.isMounted) {
                                        return d.totalStr ? ("Not mounted  •  " + d.totalStr) : "Not mounted";
                                    }
                                    if (d.usedStr && d.freeStr) {
                                        return d.usedStr + " used  •  " + d.freeStr + " free";
                                    }
                                    if (d.freeStr && d.totalStr) {
                                        return d.freeStr + " free of " + d.totalStr;
                                    }
                                    return d.mountPath || "";
                                }
                                color: appWin.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: driveCard.isMounted && Number(driveCard.modelData.totalBytes || 0) > 0
                                text: driveCard.usedPct + "%"
                                color: driveCard.usedFrac >= 0.90 ? appWin.errorColor : (driveCard.usedFrac >= 0.80 ? appWin.warningColor : appWin.textMuted)
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }

            // ── Internal Drives (hidden if empty) ───────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.internalDrives.length > 0
                objectName: "thisComputerInternalDrivesSection"

                Text {
                    text: "INTERNAL DRIVES"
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
                        model: computerRoot.internalDrives
                        delegate: driveCardComponent
                    }
                }
            }

            // ── Removable & Unmounted Volumes (hidden if empty) ─────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.removableDrives.length > 0
                objectName: "thisComputerRemovableSection"

                Text {
                    text: "REMOVABLE & EXTERNAL"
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
                        model: computerRoot.removableDrives
                        delegate: driveCardComponent
                    }
                }
            }

            // ── Network & Connected Devices (hidden if empty) ───────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.networkDrives.length > 0
                objectName: "thisComputerNetworkSection"

                Text {
                    text: "NETWORK & DEVICES"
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
                        model: computerRoot.networkDrives
                        delegate: driveCardComponent
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                radius: 10
                visible: computerRoot.allDrives.length === 0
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

            // ── Recent Files (hidden if empty) ──────────────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.recentFiles.length > 0
                objectName: "thisComputerRecentSection"

                Text {
                    text: "RECENT FILES"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: recentCol.implicitHeight + 8
                    radius: 11
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1
                    clip: true

                    Column {
                        id: recentCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 4
                        spacing: 1

                        Repeater {
                            model: computerRoot.recentFiles

                            delegate: Rectangle {
                                required property var modelData
                                width: recentCol.width
                                height: 38
                                radius: 7
                                activeFocusOnTab: true
                                color: recMouse.pressed ? appWin.pressBg : (recMouse.containsMouse ? appWin.hoverBg : "transparent")
                                border.color: activeFocus ? appWin.accentColor : "transparent"
                                border.width: activeFocus ? 2 : 0
                                Behavior on color { ColorAnimation { duration: appWin.motion.hoverMs; easing.type: appWin.motion.ease } }

                                Keys.onReturnPressed: if (typeof bridge !== "undefined" && modelData.path) bridge.openItem(modelData.path, modelData.isDir === true)
                                Keys.onEnterPressed: if (typeof bridge !== "undefined" && modelData.path) bridge.openItem(modelData.path, modelData.isDir === true)
                                Keys.onSpacePressed: if (typeof bridge !== "undefined" && modelData.path) bridge.openItem(modelData.path, modelData.isDir === true)

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 10

                                    FileVectorIcon {
                                        iconKind: modelData.iconKind || "file"
                                        iconName: modelData.iconName || ""
                                        isDir: modelData.isDir === true
                                        iconSize: 18
                                    }

                                    Text {
                                        Layout.preferredWidth: Math.min(220, recentCol.width * 0.36)
                                        text: modelData.name || ""
                                        textFormat: Text.PlainText
                                        color: appWin.textPrimary
                                        font.family: "Inter"
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        elide: Text.ElideMiddle
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.parentDir || ""
                                        textFormat: Text.PlainText
                                        color: appWin.textMuted
                                        font.family: "Inter"
                                        font.pixelSize: 11
                                        elide: Text.ElideMiddle
                                    }

                                    Text {
                                        text: modelData.modified || ""
                                        color: appWin.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 11
                                    }
                                }

                                MouseArea {
                                    id: recMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: function(mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            computerRoot.selectedRecent = modelData;
                                            computerRoot.driveMenuVisible = false;
                                            computerRoot.sortMenuOpen = false;
                                            var pt = recMouse.mapToItem(computerRoot, mouse.x, mouse.y);
                                            computerRoot.recentMenuX = pt.x;
                                            computerRoot.recentMenuY = pt.y;
                                            computerRoot.recentMenuVisible = true;
                                            return;
                                        }
                                        if (typeof bridge !== "undefined" && modelData.path) {
                                            bridge.openItem(modelData.path, modelData.isDir === true);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ── System Overview (hidden until loaded) ───────────────
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10
                visible: computerRoot.hasSysInfo
                objectName: "thisComputerSystemInfoSection"

                Text {
                    text: "SYSTEM OVERVIEW"
                    color: appWin.textMuted
                    font.family: "Inter"
                    font.pixelSize: 10
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: sysGrid.implicitHeight + 24
                    radius: 11
                    color: appWin.inputBg
                    border.color: appWin.borderSubtle
                    border.width: 1

                    GridLayout {
                        id: sysGrid
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 12
                        columns: Math.max(1, computerRoot.width >= 700 ? 4 : 2)
                        columnSpacing: 16
                        rowSpacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 2
                            visible: Boolean(computerRoot.sysInfo && computerRoot.sysInfo.hostname)
                            Text { text: "Device Name"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 10; font.weight: Font.DemiBold }
                            Text {
                                Layout.fillWidth: true
                                text: computerRoot.sysInfo.hostname || ""
                                textFormat: Text.PlainText
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 2
                            visible: Boolean(computerRoot.sysInfo && computerRoot.sysInfo.osName)
                            Text { text: "Operating System"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 10; font.weight: Font.DemiBold }
                            Text {
                                Layout.fillWidth: true
                                text: computerRoot.sysInfo.osName || ""
                                textFormat: Text.PlainText
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                visible: Boolean(computerRoot.sysInfo && computerRoot.sysInfo.kernel)
                                text: "Kernel " + (computerRoot.sysInfo.kernel || "")
                                textFormat: Text.PlainText
                                color: appWin.textMuted
                                font.family: "Inter"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 2
                            visible: Boolean(computerRoot.sysInfo && computerRoot.sysInfo.cpu)
                            Text { text: "Processor"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 10; font.weight: Font.DemiBold }
                            Text {
                                Layout.fillWidth: true
                                text: computerRoot.sysInfo.cpu || ""
                                textFormat: Text.PlainText
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: Number(computerRoot.sysInfo.cpuCores || 0) > 0
                                text: computerRoot.sysInfo.cpuCores + " logical cores"
                                color: appWin.textMuted
                                font.family: "Inter"
                                font.pixelSize: 10
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            spacing: 3
                            visible: Boolean(computerRoot.sysInfo && computerRoot.sysInfo.memorySummary)
                            Text { text: "Memory"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 10; font.weight: Font.DemiBold }
                            Text {
                                Layout.fillWidth: true
                                text: computerRoot.sysInfo.memorySummary || ""
                                textFormat: Text.PlainText
                                color: appWin.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 4
                                radius: 2
                                color: Qt.rgba(appWin.textPrimary.r, appWin.textPrimary.g, appWin.textPrimary.b, appWin.isDark ? 0.12 : 0.10)
                                clip: true
                                visible: Number(computerRoot.sysInfo.memoryFraction || 0) > 0
                                Rectangle {
                                    width: Math.max(4, Math.round(parent.width * Math.max(0.0, Math.min(1.0, Number(computerRoot.sysInfo.memoryFraction || 0)))))
                                    height: parent.height
                                    radius: 2
                                    color: appWin.accentColor
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Sort Dropdown Overlay (direct child of computerRoot above compScroll) ──
    MouseArea {
        id: sortMenuDismissBackdrop
        objectName: "thisComputerSortBackdrop"
        anchors.fill: parent
        visible: computerRoot.sortMenuOpen
        z: 100
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onPressed: function(mouse) {
            mouse.accepted = true;
            computerRoot.sortMenuOpen = false;
        }
        onWheel: function(wheel) {
            wheel.accepted = true;
            computerRoot.sortMenuOpen = false;
        }
    }

    Rectangle {
        id: sortMenuPopup
        objectName: "thisComputerSortMenu"
        visible: computerRoot.sortMenuOpen
        x: computerRoot.sortMenuX
        y: computerRoot.sortMenuY
        width: 146
        height: sortMenuCol.implicitHeight + 8
        radius: 9
        color: appWin.menuBg
        border.color: appWin.borderSubtle
        border.width: 1
        z: 110

        // Absorb clicks on menu padding/gaps so nothing behind ever receives them
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            onPressed: function(mouse) { mouse.accepted = true; }
            onWheel: function(wheel) { wheel.accepted = true; }
        }

        Column {
            id: sortMenuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 4
            spacing: 2
            z: 2

            Repeater {
                model: [
                    { id: "name", label: "Name" },
                    { id: "free", label: "Free Space" },
                    { id: "capacity", label: "Capacity" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    objectName: "thisComputerSortOpt_" + modelData.id
                    width: sortMenuCol.width
                    height: 28
                    radius: 6
                    activeFocusOnTab: true
                    readonly property bool isCurrent: computerRoot.sortMode === modelData.id
                    color: smMouse.containsMouse ? appWin.hoverBg : (isCurrent ? appWin.selectedBg : "transparent")
                    border.color: activeFocus ? appWin.accentColor : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Keys.onReturnPressed: { computerRoot.sortMode = modelData.id; computerRoot.sortMenuOpen = false; }
                    Keys.onEnterPressed: { computerRoot.sortMode = modelData.id; computerRoot.sortMenuOpen = false; }
                    Keys.onSpacePressed: { computerRoot.sortMode = modelData.id; computerRoot.sortMenuOpen = false; }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        Text {
                            Layout.fillWidth: true
                            text: modelData.label
                            color: isCurrent ? appWin.accentColor : appWin.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: isCurrent ? Font.DemiBold : Font.Normal
                        }
                        TinexusVectorIcon {
                            visible: isCurrent
                            name: "check"
                            size: 11
                            color: appWin.accentColor
                        }
                    }

                    MouseArea {
                        id: smMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            computerRoot.sortMode = modelData.id;
                            computerRoot.sortMenuOpen = false;
                        }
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
                list.push({ id: "openNewWindow", label: "Open in New Window", icon: "actions/new-window" });
                list.push({ id: "openTerminal", label: "Open in Terminal", icon: "actions/terminal" });
                list.push({ id: "copyPath", label: "Copy Path", icon: "actions/copy-path" });
            } else if (d.deviceNode) {
                list.push({ id: "copyPath", label: "Copy Device Path", icon: "actions/copy-path" });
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
            } else if (itemId === "openNewWindow" && typeof bridge !== "undefined" && d.mountPath) {
                bridge.openNewWindow(d.mountPath);
            } else if (itemId === "openTerminal" && typeof bridge !== "undefined" && d.mountPath) {
                bridge.openInTerminal(d.mountPath);
            } else if (itemId === "copyPath" && typeof bridge !== "undefined") {
                bridge.copyPath(d.mountPath || d.deviceNode || "");
            } else if (itemId === "mount" && typeof bridge !== "undefined" && d.deviceNode) {
                bridge.mountDevice(d.deviceNode);
            } else if (itemId === "eject" && typeof bridge !== "undefined") {
                bridge.ejectDevice(d.mountPath || "", d.deviceNode || "");
            } else if (itemId === "getInfo") {
                computerRoot.openDriveInfo(d);
            }
        }
    }

    // ── Right-Click Context Menu on Recent Files ────────────────────
    TinexusContextMenu {
        id: recentCtxMenu
        menuOpen: computerRoot.recentMenuVisible
        anchorX: computerRoot.recentMenuX
        anchorY: computerRoot.recentMenuY
        darkMode: appWin.isDark
        accentColor: appWin.accentColor
        accentBtnText: appWin.accentBtnText
        compositorBlurActive: false
        showFooter: false
        onCloseRequested: computerRoot.recentMenuVisible = false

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

        items: [
            { id: "open", label: "Open", icon: "actions/open", bold: true },
            { id: "showFolder", label: "Show in Folder", icon: "folders/folder" },
            { id: "copyPath", label: "Copy Path", icon: "actions/copy-path" }
        ]

        onItemTriggered: function(itemId) {
            var r = computerRoot.selectedRecent;
            if (!r || typeof bridge === "undefined") return;
            if (itemId === "open" && r.path) {
                bridge.openItem(r.path, r.isDir === true);
            } else if (itemId === "showFolder" && r.parentDir) {
                bridge.cd(r.parentDir);
                if (r.path) bridge.selectItem(r.path);
            } else if (itemId === "copyPath" && r.path) {
                bridge.copyPath(r.path);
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
        readonly property double usedFrac: d ? Math.max(0.0, Math.min(1.0, Number(d.usedFraction || 0.0))) : 0.0
        readonly property int usedPct: Math.round(usedFrac * 100)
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

                    Image {
                        id: driveInfoSysLogo
                        objectName: "driveInfoSystemLogo"
                        anchors.centerIn: parent
                        width: 28
                        height: 28
                        readonly property bool showLogo: computerRoot.isRootSystemDrive(driveInfoModal.d) &&
                                                         computerRoot.tinexusLogoUrl.length > 0
                        visible: showLogo && status !== Image.Error
                        source: showLogo ? computerRoot.tinexusLogoUrl : ""
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                        asynchronous: false
                        sourceSize: Qt.size(
                            Math.max(56, Math.ceil(width * (Screen.devicePixelRatio || 1))),
                            Math.max(56, Math.ceil(height * (Screen.devicePixelRatio || 1)))
                        )
                    }

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        visible: !driveInfoSysLogo.visible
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
                        textFormat: Text.PlainText
                        color: appWin.textPrimary
                        font.family: "Inter"
                        font.pixelSize: 15
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                    }

                    Text {
                        Layout.fillWidth: true
                        text: !driveInfoModal.d ? "Storage"
                              : (computerRoot.isNetworkDrive(driveInfoModal.d) ? "Network / External Device"
                                 : (driveInfoModal.d.isSystem ? "System Drive"
                                    : (driveInfoModal.d.isRemovable ? "Removable Storage" : "Local Storage")))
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
                        text: (driveInfoModal.d && driveInfoModal.d.usedStr) ? (driveInfoModal.d.usedStr + " used (" + driveInfoModal.usedPct + "%)") : ""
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
                    textFormat: Text.PlainText
                    color: appWin.textPrimary; font.family: "Monospace"; font.pixelSize: 11; elide: Text.ElideMiddle
                }

                Text { text: "Mount Point"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: (driveInfoModal.d && driveInfoModal.d.mountPath) ? driveInfoModal.d.mountPath : "Not mounted"
                    textFormat: Text.PlainText
                    color: appWin.textPrimary; font.family: "Monospace"; font.pixelSize: 11; elide: Text.ElideMiddle
                }

                Text { text: "File System"; color: appWin.textMuted; font.family: "Inter"; font.pixelSize: 11 }
                Text {
                    Layout.fillWidth: true
                    text: (driveInfoModal.d && driveInfoModal.d.fsType) ? driveInfoModal.d.fsType : "—"
                    textFormat: Text.PlainText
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
