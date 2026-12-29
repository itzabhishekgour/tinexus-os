// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "../../common/qml"

Window {
    id: win
    visible: true
    readonly property bool isAppsPage: typeof bridge !== "undefined" && bridge.state === "apps"
    readonly property bool isConfirmPage: typeof bridge !== "undefined" && bridge.state === "confirm"
    readonly property int maxWindowHeight: (typeof Screen !== "undefined" && Screen.desktopAvailableHeight > 0)
                                           ? Math.max(400, Screen.desktopAvailableHeight - 80)
                                           : 680
    readonly property int desiredConfirmHeight: Math.min(maxWindowHeight, Math.max(460, confirmBodyColumn.implicitHeight + 190))

    width: isAppsPage ? 640 : 540
    height: isAppsPage ? Math.min(maxWindowHeight, 520) : (isConfirmPage ? desiredConfirmHeight : 420)
    minimumWidth: 460
    minimumHeight: 360
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: (typeof bridge !== "undefined" && bridge.state === "apps") ? "Applications" : "App Installer"

    readonly property bool dark: typeof bridge !== "undefined" ? bridge.darkMode : true
    readonly property int accentIndex: typeof bridge !== "undefined" ? bridge.accentIndex : 0
    readonly property var pal: Theme.palette(dark)
    readonly property var acc: Theme.accent(dark, accentIndex)
    readonly property color bgSurface: pal.bgCanvas
    readonly property color cardBg: pal.bgCard
    readonly property color borderColor: pal.borderHairline
    readonly property color textPrimary: pal.textPrimary
    readonly property color textSecondary: pal.textSecondary
    readonly property color accentColor: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property color warnBg: dark ? Qt.rgba(pal.warning.r, pal.warning.g, pal.warning.b, 0.14) : Qt.rgba(pal.warning.r, pal.warning.g, pal.warning.b, 0.10)
    readonly property color warnBorder: Qt.rgba(pal.warning.r, pal.warning.g, pal.warning.b, dark ? 0.45 : 0.38)
    readonly property color warnText: pal.warning
    readonly property color dangerBg: dark ? Qt.rgba(pal.error.r, pal.error.g, pal.error.b, 0.16) : Qt.rgba(pal.error.r, pal.error.g, pal.error.b, 0.10)
    readonly property color dangerColor: pal.error
    readonly property color btnBg: pal.hoverFill
    readonly property color btnHoverBg: pal.pressedFill
    readonly property color btnPressBg: dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.12)
    readonly property color okColor: pal.success

    readonly property bool hasQmlChooser: (typeof chooserBridge !== "undefined" && chooserBridge && typeof tinexusChooserQmlUrl !== "undefined" && String(tinexusChooserQmlUrl).length > 0)
    property bool fileChooserOpen: false
    property string fileChooserKind: "package" // "package" | "icon"

    // Collapsible Applications sections (Installed Apps expanded, System & Built-in collapsed)
    property bool installedSectionExpanded: true
    property bool systemSectionExpanded: false

    // Live search across both sections without mutating saved collapsed/expanded state.
    property string searchQuery: ""
    readonly property bool searchActive: searchQuery.trim().length > 0

    function filterAppList(items, query) {
        var q = String(query || "").trim().toLowerCase();
        if (q.length === 0) return items;
        var res = [];
        for (var i = 0; i < items.length; ++i) {
            var it = items[i];
            var hay = ((it.name || "") + " " + (it.subtitle || "") + " " + (it.badge || "") + " " + (it.kind || "")).toLowerCase();
            if (hay.indexOf(q) >= 0) res.push(it);
        }
        return res;
    }

    readonly property var filteredInstalledItems: win.filterAppList(win.installedSectionItems, win.searchQuery)
    readonly property var filteredSystemItems: win.filterAppList(win.systemSectionItems, win.searchQuery)
    readonly property bool effectiveInstalledExpanded: win.searchActive ? (win.filteredInstalledItems.length > 0) : win.installedSectionExpanded
    readonly property bool effectiveSystemExpanded: win.searchActive ? (win.filteredSystemItems.length > 0) : win.systemSectionExpanded

    readonly property var installedSectionItems: {
        var out = [];
        if (typeof bridge === "undefined") return out;
        var managed = bridge.installedApps || [];
        for (var i = 0; i < managed.length; ++i) {
            var a = managed[i];
            var k = (a.kind || "tar").toUpperCase();
            var parts = [k, "App Installer"];
            if (a.version) parts.push(a.version);
            if (a.sizeLabel) parts.push(a.sizeLabel);
            out.push({
                origin: "installer",
                itemId: a.appId || "",
                name: a.name || "",
                kind: a.kind || "tar",
                badge: (a.kind === "deb") ? "DEB" : ((a.kind === "appimage") ? "APP" : "TAR"),
                subtitle: parts.join("  ·  "),
                iconSource: a.iconSource || "",
                canOpen: a.canOpen === true,
                canUninstall: true,
                isProtected: false
            });
        }
        var others = bridge.otherApps || [];
        for (var j = 0; j < others.length; ++j) {
            var b = others[j];
            if (b.isProtected === true) continue;
            var sub = "";
            if (b.kind === "deb") {
                sub = b.debPackage ? ("DEB  ·  " + b.debPackage) : "DEB";
            } else {
                sub = "Manual  ·  View & Open only";
            }
            out.push({
                origin: "other",
                itemId: b.desktopId || "",
                name: b.name || "",
                kind: b.kind || "manual",
                badge: (b.kind === "deb") ? "DEB" : "APP",
                subtitle: sub,
                iconSource: b.iconSource || "",
                canOpen: b.canOpen === true,
                canUninstall: b.canUninstall === true,
                isProtected: false
            });
        }
        return out;
    }

    readonly property var systemSectionItems: {
        var out = [];
        if (typeof bridge === "undefined") return out;
        var others = bridge.otherApps || [];
        for (var j = 0; j < others.length; ++j) {
            var b = others[j];
            if (b.isProtected !== true) continue;
            var parts = ["System"];
            if (b.debPackage) parts.push(b.debPackage);
            if (b.protectedReason) parts.push(b.protectedReason);
            out.push({
                origin: "other",
                itemId: b.desktopId || "",
                name: b.name || "",
                kind: b.kind || "deb",
                badge: "SYS",
                subtitle: parts.join("  ·  "),
                iconSource: b.iconSource || "",
                canOpen: b.canOpen === true,
                canUninstall: false,
                isProtected: true
            });
        }
        return out;
    }

    function openPackageChooser() {
        if (!win.hasQmlChooser || chooserLoader.status === Loader.Error) {
            openPkgDialog.open();
            return;
        }
        win.fileChooserKind = "package";
        chooserBridge.configureOpen(
            "Choose App Package",
            "",
            "App Packages (*.tar.gz *.tgz *.tar.xz *.tar.bz2 *.tar.zst *.tar *.AppImage *.deb);;All Files (*)",
            false);
        win.fileChooserOpen = true;
    }

    function openIconChooser() {
        if (!win.hasQmlChooser || chooserLoader.status === Loader.Error) {
            chooseIconDialog.open();
            return;
        }
        win.fileChooserKind = "icon";
        chooserBridge.configureOpen(
            "Choose Application Icon",
            "",
            "Images (*.png *.svg);;All Files (*)",
            false);
        win.fileChooserOpen = true;
    }

    function focusFirstValid(items) {
        for (var i = 0; i < items.length; ++i) {
            var it = items[i];
            if (it && it.visible && it.enabled) {
                it.forceActiveFocus();
                return true;
            }
        }
        return false;
    }

    function focusNeighbor(items, delta) {
        var valid = [];
        var cur = -1;
        for (var i = 0; i < items.length; ++i) {
            var it = items[i];
            if (it && it.visible && it.enabled) {
                if (it.activeFocus) cur = valid.length;
                valid.push(it);
            }
        }
        if (valid.length === 0) return false;
        var next = (cur < 0) ? 0 : (cur + delta + valid.length) % valid.length;
        valid[next].forceActiveFocus();
        return true;
    }

    function ensureVisibleInAppsScroll(item) {
        if (!item || !appsScroll.visible) return;
        var mapped = item.mapToItem(appsSections, 0, 0);
        var topY = mapped.y - 12;
        var botY = mapped.y + item.height + 12;
        if (topY < appsScroll.contentY) {
            appsScroll.contentY = Math.max(0, topY);
        } else if (botY > appsScroll.contentY + appsScroll.height) {
            appsScroll.contentY = Math.max(0, Math.min(appsScroll.contentHeight - appsScroll.height, botY - appsScroll.height));
        }
    }

    function collectAppsFocusableButtons() {
        var list = [];
        function walk(node) {
            if (!node || !node.visible) return;
            if (node.isActionBtn === true && node.enabled) {
                list.push(node);
                return;
            }
            var kids = node.children || [];
            for (var i = 0; i < kids.length; ++i) {
                walk(kids[i]);
            }
        }
        walk(appsSections);
        return list;
    }

    function focusDefaultForState() {
        if (typeof bridge === "undefined") return;
        if (bridge.confirmUninstallId && bridge.confirmUninstallId.length > 0) {
            uninstallCancelBtn.forceActiveFocus();
            return;
        }
        if (bridge.state === "confirm") {
            if (bridge.packageKind === "deb" && (bridge.debPlanBlocked || bridge.debAlreadyInstalled)) {
                win.focusFirstValid([confirmOpenBtn, confirmCancelBtn]);
            } else {
                win.focusFirstValid([confirmInstallBtn, confirmCancelBtn]);
            }
        } else if (bridge.state === "not_app") {
            if (bridge.candidateExecs.length > 0) {
                notAppList.forceActiveFocus();
            } else {
                win.focusFirstValid([notAppCloseBtn, notAppExtractBtn]);
            }
        } else if (bridge.state === "progress") {
            win.focusFirstValid([progressCancelBtn]);
        } else if (bridge.state === "installed") {
            win.focusFirstValid([installedOpenBtn, installedDoneBtn, installedAppsBtn]);
        } else if (bridge.state === "failed") {
            win.focusFirstValid([failedRetryBtn, failedCloseBtn]);
        } else if (bridge.state === "apps") {
            win.focusFirstValid([installFileBtn]);
        }
    }

    Component.onCompleted: Qt.callLater(win.focusDefaultForState)

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onStateChanged() {
            Qt.callLater(win.focusDefaultForState);
        }
        function onConfirmUninstallChanged() {
            if (bridge && bridge.confirmUninstallId && bridge.confirmUninstallId.length > 0) {
                // Focus MUST always start on Cancel when opening the uninstall confirmation modal.
                Qt.callLater(function() { uninstallCancelBtn.forceActiveFocus(); });
            } else if (bridge && bridge.state === "apps") {
                Qt.callLater(function() { installFileBtn.forceActiveFocus(); });
            }
        }
    }

    component ActionBtn: Rectangle {
        id: ab
        readonly property bool isActionBtn: true
        property string text: ""
        property string variant: "secondary" // "secondary" | "primary" | "danger"
        property var navGroup: null
        property bool autoScrollApps: false
        signal clicked()

        enabled: true
        activeFocusOnTab: enabled && visible
        implicitWidth: Math.max(84, abLabel.implicitWidth + 28)
        implicitHeight: 34
        radius: 8
        opacity: enabled ? 1.0 : 0.45
        color: {
            if (variant === "primary") {
                return abMouse.pressed ? win.acc.pressed
                       : (abMouse.containsMouse ? win.acc.hover : win.acc.primary);
            }
            if (variant === "danger") {
                return abMouse.pressed ? Qt.darker(win.pal.error, 1.15)
                       : (abMouse.containsMouse ? Qt.darker(win.pal.error, 1.06) : win.pal.error);
            }
            return abMouse.pressed ? win.btnPressBg : (abMouse.containsMouse ? win.btnHoverBg : win.btnBg);
        }
        border.color: ab.activeFocus
                      ? (variant === "secondary" ? win.accentColor : win.textPrimary)
                      : (variant === "secondary" ? win.borderColor : "transparent")
        border.width: ab.activeFocus ? 2 : (variant === "secondary" ? 1 : 0)
        Behavior on color { ColorAnimation { duration: 100 } }

        onActiveFocusChanged: {
            if (activeFocus && autoScrollApps) {
                win.ensureVisibleInAppsScroll(ab);
            }
        }

        Keys.onReturnPressed: function(event) {
            if (ab.enabled) {
                event.accepted = true;
                ab.clicked();
            }
        }
        Keys.onEnterPressed: function(event) {
            if (ab.enabled) {
                event.accepted = true;
                ab.clicked();
            }
        }
        Keys.onSpacePressed: function(event) {
            if (ab.enabled) {
                event.accepted = true;
                ab.clicked();
            }
        }
        Keys.onLeftPressed: function(event) {
            if (ab.navGroup && win.focusNeighbor(ab.navGroup, -1)) {
                event.accepted = true;
            } else if (ab.autoScrollApps && win.focusNeighbor(win.collectAppsFocusableButtons(), -1)) {
                event.accepted = true;
            }
        }
        Keys.onRightPressed: function(event) {
            if (ab.navGroup && win.focusNeighbor(ab.navGroup, 1)) {
                event.accepted = true;
            } else if (ab.autoScrollApps && win.focusNeighbor(win.collectAppsFocusableButtons(), 1)) {
                event.accepted = true;
            }
        }
        Keys.onUpPressed: function(event) {
            if (ab.autoScrollApps) {
                var btns = win.collectAppsFocusableButtons();
                var idx = btns.indexOf(ab);
                if (idx <= 0) {
                    if (searchInput.visible) searchInput.forceActiveFocus();
                    else installFileBtn.forceActiveFocus();
                } else {
                    btns[Math.max(0, idx - 1)].forceActiveFocus();
                }
                event.accepted = true;
            } else if (typeof bridge !== "undefined" && bridge.state === "confirm" && nameInput.visible) {
                nameInput.forceActiveFocus();
                event.accepted = true;
            } else if (typeof bridge !== "undefined" && bridge.state === "not_app" && notAppList.visible) {
                notAppList.forceActiveFocus();
                event.accepted = true;
            }
        }
        Keys.onDownPressed: function(event) {
            if (ab.autoScrollApps) {
                var btns = win.collectAppsFocusableButtons();
                var idx = btns.indexOf(ab);
                if (idx >= 0 && idx + 1 < btns.length) {
                    btns[idx + 1].forceActiveFocus();
                }
                event.accepted = true;
            } else if (ab === installFileBtn) {
                if (searchInput.visible) {
                    searchInput.forceActiveFocus();
                } else {
                    var listBtns = win.collectAppsFocusableButtons();
                    if (listBtns.length > 0) listBtns[0].forceActiveFocus();
                }
                event.accepted = true;
            }
        }

        // Outer halo ring on primary/danger buttons so keyboard focus reads cleanly.
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            radius: 10
            color: "transparent"
            border.color: win.accentColor
            border.width: 2
            visible: ab.activeFocus && ab.variant !== "secondary"
            opacity: 0.75
        }

        Text {
            id: abLabel
            anchors.centerIn: parent
            text: ab.text
            color: ab.variant === "primary" ? win.accentBtnText
                   : (ab.variant === "danger" ? "#FFFFFF" : win.textPrimary)
            font.family: "Inter"
            font.pixelSize: 13
            font.weight: ab.variant === "secondary" ? Font.Medium : Font.DemiBold
        }

        MouseArea {
            id: abMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: ab.enabled
            cursorShape: ab.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: {
                ab.forceActiveFocus();
                ab.clicked();
            }
        }
    }

    component SectionHeader: Rectangle {
        id: sh
        readonly property bool isActionBtn: true
        property string title: ""
        property int count: 0
        property bool expanded: true
        signal toggled()

        Layout.fillWidth: true
        Layout.preferredHeight: 32
        radius: 8
        activeFocusOnTab: visible && enabled
        color: shMouse.pressed ? win.btnPressBg : (shMouse.containsMouse ? win.btnHoverBg : "transparent")
        border.color: sh.activeFocus ? win.accentColor : "transparent"
        border.width: sh.activeFocus ? 2 : 0

        onActiveFocusChanged: {
            if (activeFocus) win.ensureVisibleInAppsScroll(sh);
        }

        Keys.onReturnPressed: function(event) { event.accepted = true; sh.toggled(); }
        Keys.onEnterPressed: function(event) { event.accepted = true; sh.toggled(); }
        Keys.onSpacePressed: function(event) { event.accepted = true; sh.toggled(); }
        Keys.onUpPressed: function(event) {
            var btns = win.collectAppsFocusableButtons();
            var idx = btns.indexOf(sh);
            if (idx <= 0) {
                if (searchInput.visible) searchInput.forceActiveFocus();
                else installFileBtn.forceActiveFocus();
            } else {
                btns[idx - 1].forceActiveFocus();
            }
            event.accepted = true;
        }
        Keys.onDownPressed: function(event) {
            var btns = win.collectAppsFocusableButtons();
            var idx = btns.indexOf(sh);
            if (idx >= 0 && idx + 1 < btns.length) btns[idx + 1].forceActiveFocus();
            event.accepted = true;
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 8

            Text {
                text: "▾"
                color: win.textSecondary
                font.pixelSize: 13
                rotation: sh.expanded ? 0 : -90
                transformOrigin: Item.Center
                Behavior on rotation { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
            }
            Text {
                text: sh.title
                color: win.textPrimary
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: Font.DemiBold
            }
            Rectangle {
                implicitWidth: Math.max(22, countTxt.implicitWidth + 10)
                implicitHeight: 18
                radius: 9
                color: win.btnBg
                border.color: win.borderColor
                border.width: 1
                Text {
                    id: countTxt
                    anchors.centerIn: parent
                    text: String(sh.count)
                    color: win.textSecondary
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
            }
            Item { Layout.fillWidth: true }
        }

        MouseArea {
            id: shMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                sh.forceActiveFocus();
                sh.toggled();
            }
        }
    }

    component AppRow: Rectangle {
        id: rowItem
        required property var modelData
        Layout.fillWidth: true
        Layout.preferredHeight: 60
        radius: 10
        color: win.cardBg
        border.color: win.borderColor
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 38
                Layout.preferredHeight: 38
                radius: 9
                color: win.bgSurface
                border.color: win.borderColor
                border.width: 1
                Image {
                    anchors.fill: parent
                    anchors.margins: 4
                    source: rowItem.modelData.iconSource || ""
                    fillMode: Image.PreserveAspectFit
                    visible: source.toString().length > 0
                }
                Text {
                    anchors.centerIn: parent
                    visible: !(rowItem.modelData.iconSource && rowItem.modelData.iconSource.length > 0)
                    text: rowItem.modelData.badge || "APP"
                    color: win.accentColor
                    font.pixelSize: 10
                    font.weight: Font.Bold
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: rowItem.modelData.name || ""
                    color: win.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: rowItem.modelData.subtitle || ""
                    color: win.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            ActionBtn {
                visible: rowItem.modelData.canOpen === true
                implicitHeight: 30
                implicitWidth: 68
                text: "Open"
                autoScrollApps: true
                onClicked: {
                    if (rowItem.modelData.origin === "installer") {
                        bridge.openAppById(rowItem.modelData.itemId);
                    } else {
                        bridge.openOtherApp(rowItem.modelData.itemId);
                    }
                }
            }
            ActionBtn {
                visible: rowItem.modelData.canUninstall === true
                implicitHeight: 30
                implicitWidth: 82
                text: "Uninstall"
                autoScrollApps: true
                onClicked: {
                    if (rowItem.modelData.origin === "installer") {
                        bridge.requestUninstall(rowItem.modelData.itemId);
                    } else {
                        bridge.requestOtherDebUninstall(rowItem.modelData.itemId);
                    }
                }
            }
            Rectangle {
                visible: rowItem.modelData.isProtected === true
                implicitWidth: protLabel.implicitWidth + 16
                implicitHeight: 24
                radius: 6
                color: win.btnBg
                border.color: win.borderColor
                border.width: 1
                Text {
                    id: protLabel
                    anchors.centerIn: parent
                    text: "Protected"
                    color: win.textSecondary
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
            }
        }
    }

    // Fallback only if shared Tinexus chooser QML fails to load
    FileDialog {
        id: openPkgDialog
        title: "Choose App Package"
        nameFilters: ["App Packages (*.tar.gz *.tgz *.tar.xz *.tar.bz2 *.tar.zst *.tar *.AppImage *.deb)", "All files (*)"]
        onAccepted: {
            if (typeof bridge !== "undefined") bridge.loadPackage(selectedFile.toString());
        }
    }

    FileDialog {
        id: chooseIconDialog
        title: "Choose Application Icon"
        nameFilters: ["Images (*.png *.svg)", "All files (*)"]
        onAccepted: {
            if (typeof bridge !== "undefined") bridge.setCustomIconPath(selectedFile.toString());
        }
    }

    Connections {
        target: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge : null
        function onAccepted(paths) {
            if (!win.fileChooserOpen) return;
            win.fileChooserOpen = false;
            if (paths && paths.length > 0 && typeof bridge !== "undefined") {
                if (win.fileChooserKind === "icon") {
                    bridge.setCustomIconPath(paths[0]);
                } else {
                    bridge.loadPackage(paths[0]);
                }
            }
        }
        function onCancelled() {
            win.fileChooserOpen = false;
        }
    }

    Loader {
        id: chooserLoader
        active: win.hasQmlChooser
        source: win.hasQmlChooser ? tinexusChooserQmlUrl : ""
        onLoaded: {
            if (item) {
                item.ownerWindow = win;
                item.fcBridge = chooserBridge;
                item.modalEnabled = true;
                item.isDark = Qt.binding(function() { return win.dark; });
                item.accentIndex = Qt.binding(function() { return win.accentIndex; });
                item.visible = Qt.binding(function() { return win.fileChooserOpen; });
            }
        }
        onStatusChanged: {
            if (status === Loader.Error && win.fileChooserOpen) {
                win.fileChooserOpen = false;
                if (win.fileChooserKind === "icon") chooseIconDialog.open();
                else openPkgDialog.open();
            }
        }
    }

    RoundedWindowFrame {
        id: frame
        anchors.fill: parent
        fillColor: win.bgSurface
        borderColor: win.borderColor
        cornerRadius: 12

        Shortcut {
            sequence: "Ctrl+F"
            enabled: !win.fileChooserOpen && !uninstallModal.visible && typeof bridge !== "undefined" && bridge.state === "apps"
            onActivated: searchInput.forceActiveFocus()
        }

        Shortcut {
            sequence: "Escape"
            enabled: !win.fileChooserOpen
            onActivated: {
                if (typeof bridge !== "undefined" && bridge.confirmUninstallId.length > 0) {
                    bridge.cancelUninstallConfirm();
                } else if (typeof bridge !== "undefined" && bridge.state === "progress") {
                    if (bridge.canCancelOperation) bridge.cancelOperation();
                } else if (typeof bridge !== "undefined" && bridge.state === "apps" && win.searchActive) {
                    searchInput.text = "";
                    win.searchQuery = "";
                } else {
                    win.close();
                }
            }
        }

        // Title bar (matches Files / Editor / Photos / Monitor ssdTitleBg + ssdDivider)
        Rectangle {
            id: titleBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 44
            color: win.pal.ssdTitleBg

            DragHandler {
                grabPermissions: PointerHandler.CanTakeOverFromAnything
                onActiveChanged: {
                    if (active) win.startSystemMove();
                }
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: (typeof bridge !== "undefined" && bridge.state === "apps") ? "Applications" : "App Installer"
                color: win.pal.ssdTitleText
                font.family: "Inter"
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }

            WindowControls {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                targetWindow: win
                showMaximize: false
                showMinimize: true
                isDark: win.dark
                accentIndex: win.accentIndex
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: win.pal.ssdDivider
            }
        }

        // Main content area (disabled while uninstall modal is open so focus/clicks stay trapped)
        Item {
            id: mainContent
            enabled: !uninstallModal.visible
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: titleBar.bottom
            anchors.bottom: parent.bottom
            anchors.margins: 20

            // ── CONFIRM STATE ─────────────────────────────────────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                visible: typeof bridge !== "undefined" && bridge.state === "confirm"

                // Header (always pinned at top)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    Rectangle {
                        Layout.preferredWidth: 58; Layout.preferredHeight: 58; radius: 14
                        color: win.cardBg
                        border.color: win.borderColor
                        border.width: 1

                        Image {
                            anchors.fill: parent
                            anchors.margins: 6
                            source: typeof bridge !== "undefined" ? bridge.iconSource : ""
                            fillMode: Image.PreserveAspectFit
                            visible: source.toString().length > 0
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: typeof bridge === "undefined" || bridge.iconSource.length === 0
                            text: (typeof bridge !== "undefined" && bridge.packageKind === "deb") ? "DEB"
                                  : ((typeof bridge !== "undefined" && bridge.packageKind === "appimage") ? "APP" : "TAR")
                            color: win.accentColor
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.Bold
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Text {
                                visible: typeof bridge === "undefined" || bridge.packageKind !== "deb" || (!bridge.debPlanBlocked && !bridge.debAlreadyInstalled)
                                text: "Install"
                                color: win.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 13
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 30
                                radius: 7
                                color: nameInput.activeFocus ? win.btnHoverBg : win.cardBg
                                border.color: nameInput.activeFocus ? win.accentColor
                                              : ((typeof bridge !== "undefined" && !bridge.metadataConfident) ? win.warnBorder : win.borderColor)
                                border.width: 1
                                visible: typeof bridge !== "undefined" && bridge.packageKind !== "deb"

                                TextInput {
                                    id: nameInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: TextInput.AlignVCenter
                                    activeFocusOnTab: true
                                    clip: true
                                    color: win.textPrimary
                                    selectionColor: win.accentColor
                                    selectedTextColor: win.accentBtnText
                                    font.family: "Inter"
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold
                                    text: typeof bridge !== "undefined" ? bridge.appName : ""
                                    onTextEdited: if (typeof bridge !== "undefined") bridge.appName = text
                                    Keys.onDownPressed: function(event) {
                                        if (chooseIconBtn.visible) chooseIconBtn.forceActiveFocus();
                                        else win.focusFirstValid([confirmInstallBtn, confirmCancelBtn]);
                                        event.accepted = true;
                                    }
                                    Keys.onReturnPressed: function(event) {
                                        if (confirmInstallBtn.visible && confirmInstallBtn.enabled) {
                                            event.accepted = true;
                                            confirmInstallBtn.clicked();
                                        }
                                    }
                                    Keys.onEnterPressed: function(event) {
                                        if (confirmInstallBtn.visible && confirmInstallBtn.enabled) {
                                            event.accepted = true;
                                            confirmInstallBtn.clicked();
                                        }
                                    }
                                }
                            }
                            Text {
                                visible: typeof bridge !== "undefined" && bridge.packageKind === "deb"
                                text: {
                                    if (typeof bridge === "undefined") return "";
                                    if (bridge.debAlreadyInstalled) return bridge.appName + " is Already Installed";
                                    if (bridge.debPlanBlocked) return "Cannot Install " + bridge.appName;
                                    return bridge.appName + "?";
                                }
                                color: (typeof bridge !== "undefined" && bridge.debPlanBlocked) ? win.dangerColor : win.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                        Text {
                            text: {
                                if (typeof bridge === "undefined") return "";
                                if (!bridge.metadataConfident && bridge.packageKind !== "deb") {
                                    return "Verify app name and icon before installing · " + bridge.sourceLabel;
                                }
                                return bridge.sourceLabel;
                            }
                            color: (typeof bridge !== "undefined" && !bridge.metadataConfident && bridge.packageKind !== "deb")
                                   ? win.warnText : win.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                // Scrollable middle content so long plans/refusal lists never push buttons off-screen
                Flickable {
                    id: confirmScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: confirmBodyColumn.implicitHeight + 4
                    boundsBehavior: Flickable.StopAtBounds

                    ColumnLayout {
                        id: confirmBodyColumn
                        width: confirmScroll.width
                        spacing: 12

                // Icon selector strip for archives / AppImages (allows picking a detected candidate or custom PNG/SVG)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: typeof bridge !== "undefined" && bridge.packageKind !== "deb" &&
                             (bridge.candidateIconPreviews.length > 1 || !bridge.metadataConfident || bridge.iconSource.length === 0)

                    Text {
                        text: "Icon"
                        color: win.textSecondary
                        font.pixelSize: 11
                    }
                    Repeater {
                        model: typeof bridge !== "undefined" ? bridge.candidateIconPreviews.slice(0, 6) : []
                        delegate: Rectangle {
                            required property string modelData
                            required property int index
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            radius: 6
                            color: win.cardBg
                            border.color: (typeof bridge !== "undefined" && bridge.selectedIconIndex === index) ? win.accentColor : win.borderColor
                            border.width: (typeof bridge !== "undefined" && bridge.selectedIconIndex === index) ? 2 : 1
                            Image {
                                anchors.fill: parent
                                anchors.margins: 3
                                source: modelData
                                fillMode: Image.PreserveAspectFit
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (typeof bridge !== "undefined") bridge.selectedIconIndex = index
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: chooseIconBtn
                        implicitHeight: 26
                        implicitWidth: 96
                        text: "Choose Icon…"
                        onClicked: win.openIconChooser()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    radius: 10
                    color: win.cardBg
                    border.color: win.borderColor
                    border.width: 1
                    implicitHeight: metaGrid.implicitHeight + 20

                    GridLayout {
                        id: metaGrid
                        anchors.fill: parent
                        anchors.margins: 10
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 6

                        Text { text: "Size"; color: win.textSecondary; font.pixelSize: 12 }
                        Text { text: typeof bridge !== "undefined" ? bridge.sizeLabel : ""; color: win.textPrimary; font.pixelSize: 12; font.weight: Font.Medium }

                        Text { text: "Location"; color: win.textSecondary; font.pixelSize: 12 }
                        Text { text: typeof bridge !== "undefined" ? bridge.destinationLabel : ""; color: win.textPrimary; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }

                        Text {
                            visible: typeof bridge !== "undefined" && bridge.appVersion.length > 0
                            text: "Version"; color: win.textSecondary; font.pixelSize: 12
                        }
                        Text {
                            visible: typeof bridge !== "undefined" && bridge.appVersion.length > 0
                            text: typeof bridge !== "undefined" ? bridge.appVersion : ""
                            color: win.textPrimary; font.pixelSize: 12
                        }
                    }
                }

                // Full .deb install plan or neutral Already Installed banner (scrollable for long plans)
                Rectangle {
                    id: planCard
                    Layout.fillWidth: true
                    visible: typeof bridge !== "undefined" && bridge.packageKind === "deb"
                    radius: 9
                    color: (typeof bridge !== "undefined" && bridge.debPlanBlocked) ? win.dangerBg : win.cardBg
                    border.color: (typeof bridge !== "undefined" && bridge.debPlanBlocked) ? win.dangerColor : win.borderColor
                    border.width: 1
                    implicitHeight: Math.min(200, planTitle.implicitHeight + planCol.implicitHeight + 22)
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6

                        Text {
                            id: planTitle
                            Layout.fillWidth: true
                            text: {
                                if (typeof bridge === "undefined") return "";
                                if (bridge.debAlreadyInstalled) return "Already Installed";
                                if (bridge.debPlanPending) return "Checking install plan…";
                                if (bridge.debPlanBlocked) return "Install Refused";
                                return "Verified Install Plan";
                            }
                            color: (typeof bridge !== "undefined" && bridge.debPlanBlocked) ? win.dangerColor : win.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        Flickable {
                            id: planFlick
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: width
                            contentHeight: planCol.implicitHeight
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar {
                                policy: planFlick.contentHeight > planFlick.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
                                width: 6
                            }

                            ColumnLayout {
                                id: planCol
                                width: planFlick.width - (planFlick.contentHeight > planFlick.height ? 10 : 0)
                                spacing: 4

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    visible: typeof bridge !== "undefined" && bridge.debPlanInstall.length > 0
                                    text: typeof bridge !== "undefined" ? ("Install: " + bridge.debPlanInstall.join(", ")) : ""
                                    color: win.textSecondary
                                    font.pixelSize: 11
                                }
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    visible: typeof bridge !== "undefined" && bridge.debPlanUpgrade.length > 0
                                    text: typeof bridge !== "undefined" ? ("Upgrade: " + bridge.debPlanUpgrade.join(", ")) : ""
                                    color: win.textSecondary
                                    font.pixelSize: 11
                                }
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    visible: typeof bridge !== "undefined" && bridge.debPlanRemove.length > 0
                                    text: typeof bridge !== "undefined" ? ("Would remove: " + bridge.debPlanRemove.join(", ")) : ""
                                    color: win.dangerColor
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                }
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    visible: typeof bridge !== "undefined" && bridge.debPlanDowngrade.length > 0
                                    text: typeof bridge !== "undefined" ? ("Would downgrade: " + bridge.debPlanDowngrade.join(", ")) : ""
                                    color: win.dangerColor
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                }
                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    visible: typeof bridge !== "undefined" && bridge.debPlanSummary.length > 0
                                    text: typeof bridge !== "undefined" ? bridge.debPlanSummary : ""
                                    color: (typeof bridge !== "undefined" && bridge.debPlanBlocked) ? win.dangerColor : win.textSecondary
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    radius: 9
                    color: (typeof bridge !== "undefined" && !bridge.canInstall && bridge.packageKind === "deb") ? win.dangerBg : win.warnBg
                    border.color: (typeof bridge !== "undefined" && !bridge.canInstall && bridge.packageKind === "deb") ? win.dangerColor : win.warnBorder
                    border.width: 1
                    implicitHeight: warnLabel.implicitHeight + 18
                    visible: typeof bridge === "undefined" || bridge.packageKind !== "deb" || (!bridge.debPlanBlocked && !bridge.debAlreadyInstalled)

                    Text {
                        id: warnLabel
                        anchors.fill: parent
                        anchors.margins: 9
                        wrapMode: Text.WordWrap
                        text: typeof bridge !== "undefined" ? bridge.warningText : ""
                        color: (typeof bridge !== "undefined" && !bridge.canInstall && bridge.packageKind === "deb") ? win.dangerColor : win.warnText
                        font.family: "Inter"
                        font.pixelSize: 12
                    }
                }
                    }
                }

                // Always-visible pinned bottom buttons
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    ActionBtn {
                        id: confirmExtractBtn
                        visible: typeof bridge !== "undefined" && bridge.canExtractOnly
                        text: "Extract Only"
                        navGroup: [confirmExtractBtn, confirmCancelBtn, confirmOpenBtn, confirmInstallBtn]
                        onClicked: bridge.startExtractOnly()
                    }
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: confirmCancelBtn
                        text: (typeof bridge !== "undefined" && bridge.packageKind === "deb" && (bridge.debPlanBlocked || bridge.debAlreadyInstalled))
                              ? "Close" : "Cancel"
                        navGroup: [confirmExtractBtn, confirmCancelBtn, confirmOpenBtn, confirmInstallBtn]
                        onClicked: win.close()
                    }
                    ActionBtn {
                        id: confirmOpenBtn
                        variant: "primary"
                        visible: typeof bridge !== "undefined" && bridge.packageKind === "deb" && bridge.debAlreadyInstalled && bridge.canOpenAlreadyInstalled
                        text: "Open"
                        navGroup: [confirmExtractBtn, confirmCancelBtn, confirmOpenBtn, confirmInstallBtn]
                        onClicked: bridge.openAlreadyInstalledDeb()
                    }
                    ActionBtn {
                        id: confirmInstallBtn
                        variant: "primary"
                        visible: typeof bridge === "undefined" || bridge.packageKind !== "deb" || (!bridge.debPlanBlocked && !bridge.debAlreadyInstalled)
                        text: "Install"
                        enabled: typeof bridge !== "undefined" && bridge.canInstall
                        navGroup: [confirmExtractBtn, confirmCancelBtn, confirmOpenBtn, confirmInstallBtn]
                        onClicked: bridge.startInstall()
                    }
                }
            }

            // ── NOT AN APP / PICK PROGRAM STATE ──────────────────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                visible: typeof bridge !== "undefined" && bridge.state === "not_app"

                Text {
                    text: (typeof bridge !== "undefined" && bridge.canExtractOnly) ? "Choose a Program to Launch" : "Not an Installable App"
                    color: win.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: typeof bridge !== "undefined" ? bridge.errorText : ""
                    color: win.textSecondary
                    font.pixelSize: 12
                }

                ListView {
                    id: notAppList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    activeFocusOnTab: visible && count > 0
                    keyNavigationEnabled: true
                    visible: typeof bridge !== "undefined" && bridge.candidateExecs.length > 0
                    model: typeof bridge !== "undefined" ? bridge.candidateExecs : []
                    onCurrentIndexChanged: {
                        if (typeof bridge !== "undefined" && currentIndex >= 0 && currentIndex < bridge.candidateExecs.length) {
                            bridge.selectedExec = bridge.candidateExecs[currentIndex];
                        }
                    }
                    Keys.onReturnPressed: function(event) {
                        if (notAppInstallBtn.visible && notAppInstallBtn.enabled) {
                            event.accepted = true;
                            notAppInstallBtn.clicked();
                        }
                    }
                    Keys.onEnterPressed: function(event) {
                        if (notAppInstallBtn.visible && notAppInstallBtn.enabled) {
                            event.accepted = true;
                            notAppInstallBtn.clicked();
                        }
                    }
                    Keys.onRightPressed: function(event) {
                        win.focusFirstValid([notAppInstallBtn, notAppCloseBtn, notAppExtractBtn]);
                        event.accepted = true;
                    }
                    delegate: Rectangle {
                        required property string modelData
                        required property int index
                        width: ListView.view.width
                        height: 34
                        radius: 7
                        readonly property bool sel: typeof bridge !== "undefined" && bridge.selectedExec === modelData
                        color: sel ? Qt.rgba(win.accentColor.r, win.accentColor.g, win.accentColor.b, 0.22) : win.cardBg
                        border.color: sel ? win.accentColor : "transparent"
                        border.width: sel ? (notAppList.activeFocus ? 2 : 1) : 0
                        Text {
                            anchors.left: parent.left; anchors.leftMargin: 10
                            anchors.right: parent.right; anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData
                            color: win.textPrimary
                            elide: Text.ElideMiddle
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                notAppList.currentIndex = index;
                                notAppList.forceActiveFocus();
                                if (typeof bridge !== "undefined") bridge.selectedExec = modelData;
                            }
                        }
                    }
                }

                Item {
                    Layout.fillHeight: true
                    visible: typeof bridge === "undefined" || bridge.candidateExecs.length === 0
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    ActionBtn {
                        id: notAppExtractBtn
                        visible: typeof bridge !== "undefined" && bridge.canExtractOnly
                        text: "Extract Only"
                        navGroup: [notAppExtractBtn, notAppCloseBtn, notAppInstallBtn]
                        onClicked: bridge.startExtractOnly()
                    }
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: notAppCloseBtn
                        text: "Close"
                        navGroup: [notAppExtractBtn, notAppCloseBtn, notAppInstallBtn]
                        onClicked: win.close()
                    }
                    ActionBtn {
                        id: notAppInstallBtn
                        variant: "primary"
                        visible: typeof bridge !== "undefined" && bridge.candidateExecs.length > 0
                        enabled: typeof bridge !== "undefined" && bridge.selectedExec.length > 0
                        text: "Install Selected"
                        navGroup: [notAppExtractBtn, notAppCloseBtn, notAppInstallBtn]
                        onClicked: bridge.startInstall()
                    }
                }
            }

            // ── PROGRESS STATE ───────────────────────────────────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 16
                visible: typeof bridge !== "undefined" && bridge.state === "progress"

                Item { Layout.fillHeight: true }
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 52
                    Layout.preferredHeight: 52
                    radius: 12
                    color: win.cardBg
                    border.color: win.borderColor
                    border.width: 1
                    Image {
                        anchors.fill: parent
                        anchors.margins: 6
                        source: typeof bridge !== "undefined" ? bridge.iconSource : ""
                        fillMode: Image.PreserveAspectFit
                        visible: source.toString().length > 0
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: typeof bridge === "undefined" || bridge.iconSource.length === 0
                        text: (typeof bridge !== "undefined" && bridge.packageKind === "deb") ? "DEB"
                              : ((typeof bridge !== "undefined" && bridge.packageKind === "appimage") ? "APP" : "TAR")
                        color: win.accentColor
                        font.family: "Inter"
                        font.pixelSize: 11
                        font.weight: Font.Bold
                    }
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: (typeof bridge !== "undefined" && bridge.progressTitle.length > 0)
                          ? bridge.progressTitle
                          : "Working..."
                    color: win.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                }
                Rectangle {
                    id: progressTrack
                    Layout.fillWidth: true
                    Layout.leftMargin: 24
                    Layout.rightMargin: 24
                    Layout.preferredHeight: 8
                    radius: 4
                    color: win.btnBg
                    border.color: win.borderColor
                    border.width: 1
                    clip: true

                    readonly property bool isIndet: typeof bridge !== "undefined" && bridge.progressIndeterminate
                    readonly property real frac: typeof bridge !== "undefined" ? Math.max(0.0, Math.min(1.0, bridge.progressValue)) : 0.0

                    Rectangle {
                        height: parent.height
                        radius: 4
                        color: win.accentColor
                        width: progressTrack.isIndet ? parent.width * 0.28 : Math.max(0, parent.width * progressTrack.frac)
                        x: progressTrack.isIndet ? indetAnim.pos * (parent.width - width) : 0
                        QtObject {
                            id: indetAnim
                            property real pos: 0.0
                            NumberAnimation on pos {
                                running: progressTrack.visible && progressTrack.isIndet
                                loops: Animation.Infinite
                                from: 0.0; to: 1.0; duration: 1100
                                easing.type: Easing.InOutSine
                            }
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideMiddle
                    text: typeof bridge !== "undefined" ? bridge.statusText : ""
                    color: win.textSecondary
                    font.pixelSize: 12
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: progressCancelBtn
                        enabled: typeof bridge === "undefined" || bridge.canCancelOperation
                        text: "Cancel"
                        onClicked: if (typeof bridge !== "undefined") bridge.cancelOperation()
                    }
                }
            }

            // ── INSTALLED STATE ──────────────────────────────────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                visible: typeof bridge !== "undefined" && bridge.state === "installed"

                Item { Layout.fillHeight: true }
                Item {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 64
                    Layout.preferredHeight: 64
                    Rectangle {
                        anchors.centerIn: parent
                        width: 56; height: 56; radius: 14
                        color: win.cardBg
                        border.color: win.borderColor
                        border.width: 1
                        visible: typeof bridge !== "undefined" && bridge.iconSource.length > 0
                        Image {
                            anchors.fill: parent
                            anchors.margins: 6
                            source: typeof bridge !== "undefined" ? bridge.iconSource : ""
                            fillMode: Image.PreserveAspectFit
                        }
                    }
                    Rectangle {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.rightMargin: (typeof bridge !== "undefined" && bridge.iconSource.length > 0) ? 0 : 4
                        anchors.bottomMargin: (typeof bridge !== "undefined" && bridge.iconSource.length > 0) ? 0 : 4
                        width: (typeof bridge !== "undefined" && bridge.iconSource.length > 0) ? 24 : 56
                        height: width
                        radius: width / 2
                        color: (typeof bridge !== "undefined" && bridge.iconSource.length > 0)
                               ? win.okColor
                               : Qt.rgba(win.okColor.r, win.okColor.g, win.okColor.b, 0.16)
                        Text {
                            anchors.centerIn: parent
                            text: "✓"
                            color: (typeof bridge !== "undefined" && bridge.iconSource.length > 0) ? "#FFFFFF" : win.okColor
                            font.pixelSize: (typeof bridge !== "undefined" && bridge.iconSource.length > 0) ? 14 : 28
                            font.weight: Font.Bold
                        }
                    }
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: (typeof bridge !== "undefined" && bridge.extractedResultPath.length > 0)
                          ? "Archive Extracted"
                          : (typeof bridge !== "undefined" ? (bridge.appName + " is Installed") : "Installed")
                    color: win.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: (typeof bridge !== "undefined" && bridge.extractedResultPath.length > 0)
                          ? bridge.extractedResultPath
                          : "It is now available in the Launcher and Overview."
                    color: win.textSecondary
                    font.pixelSize: 12
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    ActionBtn {
                        id: installedAppsBtn
                        text: "Applications"
                        navGroup: [installedAppsBtn, installedDoneBtn, installedOpenBtn]
                        onClicked: bridge.showApplicationsPage()
                    }
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: installedDoneBtn
                        text: "Done"
                        navGroup: [installedAppsBtn, installedDoneBtn, installedOpenBtn]
                        onClicked: win.close()
                    }
                    ActionBtn {
                        id: installedOpenBtn
                        variant: "primary"
                        visible: typeof bridge !== "undefined" && (bridge.canOpenInstalled || bridge.extractedResultPath.length > 0)
                        text: (typeof bridge !== "undefined" && bridge.extractedResultPath.length > 0) ? "Open Folder" : "Open"
                        navGroup: [installedAppsBtn, installedDoneBtn, installedOpenBtn]
                        onClicked: {
                            if (bridge.extractedResultPath.length > 0) bridge.openExtractedFolder();
                            else bridge.openInstalledApp();
                        }
                    }
                }
            }

            // ── FAILED STATE ─────────────────────────────────────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                visible: typeof bridge !== "undefined" && bridge.state === "failed"

                Item { Layout.fillHeight: true }
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 56; Layout.preferredHeight: 56; radius: 28
                    color: win.dangerBg
                    Text { anchors.centerIn: parent; text: "!"; color: win.dangerColor; font.pixelSize: 28; font.weight: Font.Bold }
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: typeof bridge !== "undefined" ? bridge.failedTitle : "Installation Failed"
                    color: win.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: typeof bridge !== "undefined" ? bridge.errorText : ""
                    color: win.textSecondary
                    font.pixelSize: 12
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    ActionBtn {
                        id: failedRetryBtn
                        visible: typeof bridge !== "undefined" && bridge.sourcePath.length > 0 && bridge.canInstall
                        text: "Try Again"
                        navGroup: [failedRetryBtn, failedCloseBtn]
                        onClicked: bridge.backToConfirm()
                    }
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: failedCloseBtn
                        text: "Close"
                        navGroup: [failedRetryBtn, failedCloseBtn]
                        onClicked: win.close()
                    }
                }
            }

            // ── APPLICATIONS LIST PAGE ───────────────────────────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 12
                visible: typeof bridge !== "undefined" && bridge.state === "apps"

                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout {
                        spacing: 2
                        Text { text: "Applications"; color: win.textPrimary; font.family: "Inter"; font.pixelSize: 16; font.weight: Font.DemiBold }
                        Text { text: "Manage apps installed on this computer"; color: win.textSecondary; font.pixelSize: 12 }
                    }
                    Item { Layout.fillWidth: true }
                    ActionBtn {
                        id: installFileBtn
                        text: "Install File…"
                        onClicked: win.openPackageChooser()
                    }
                }

                // Search bar (filters both Installed Apps and System & Built-in; restores collapsed state on clear)
                Rectangle {
                    id: searchBarBox
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    radius: 8
                    color: win.pal.inputBg
                    border.color: searchInput.activeFocus ? win.accentColor : win.pal.inputBorder
                    border.width: searchInput.activeFocus ? 2 : 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 6

                        Text {
                            text: "⌕"
                            color: win.textSecondary
                            font.pixelSize: 15
                        }

                        TextInput {
                            id: searchInput
                            Layout.fillWidth: true
                            verticalAlignment: TextInput.AlignVCenter
                            activeFocusOnTab: true
                            clip: true
                            color: win.textPrimary
                            selectionColor: win.accentColor
                            selectedTextColor: win.accentBtnText
                            font.family: "Inter"
                            font.pixelSize: 12
                            onTextChanged: win.searchQuery = text

                            Keys.onUpPressed: function(event) {
                                installFileBtn.forceActiveFocus();
                                event.accepted = true;
                            }
                            Keys.onDownPressed: function(event) {
                                var listBtns = win.collectAppsFocusableButtons();
                                if (listBtns.length > 0) listBtns[0].forceActiveFocus();
                                event.accepted = true;
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                visible: searchInput.text.length === 0
                                text: "Search installed and system apps… (Ctrl+F)"
                                color: win.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                        }

                        Rectangle {
                            id: clearSearchBtn
                            visible: win.searchActive
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            radius: 10
                            color: clearSearchMouse.containsMouse ? win.btnHoverBg : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "×"
                                color: win.textSecondary
                                font.pixelSize: 14
                            }
                            MouseArea {
                                id: clearSearchMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    searchInput.text = "";
                                    win.searchQuery = "";
                                    searchInput.forceActiveFocus();
                                }
                            }
                        }
                    }
                }

                // Drag-and-drop feedback notice (multiple files / folder / unsupported type)
                Rectangle {
                    Layout.fillWidth: true
                    visible: typeof bridge !== "undefined" && bridge.dropNoticeText.length > 0
                    radius: 8
                    color: (typeof bridge !== "undefined" && bridge.dropNoticeError) ? win.dangerBg : win.cardBg
                    border.color: (typeof bridge !== "undefined" && bridge.dropNoticeError) ? win.dangerColor : win.borderColor
                    border.width: 1
                    implicitHeight: dropNoticeRow.implicitHeight + 12

                    RowLayout {
                        id: dropNoticeRow
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: typeof bridge !== "undefined" ? bridge.dropNoticeText : ""
                            color: (typeof bridge !== "undefined" && bridge.dropNoticeError) ? win.dangerColor : win.textPrimary
                            font.pixelSize: 11
                        }
                        Rectangle {
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            radius: 10
                            color: dismissNoticeMouse.containsMouse ? win.btnHoverBg : "transparent"
                            Text { anchors.centerIn: parent; text: "×"; color: win.textSecondary; font.pixelSize: 14 }
                            MouseArea {
                                id: dismissNoticeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (typeof bridge !== "undefined") bridge.clearDropNotice()
                            }
                        }
                    }
                }

                Flickable {
                    id: appsScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: appsSections.implicitHeight + 8
                    boundsBehavior: Flickable.StopAtBounds

                    ColumnLayout {
                        id: appsSections
                        width: appsScroll.width
                        spacing: 14

                        // Section 1: Installed Apps (expanded by default)
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: !win.searchActive || win.filteredInstalledItems.length > 0

                            SectionHeader {
                                id: installedHeader
                                title: "Installed Apps"
                                count: win.filteredInstalledItems.length
                                expanded: win.effectiveInstalledExpanded
                                onToggled: {
                                    if (!win.searchActive) win.installedSectionExpanded = !win.installedSectionExpanded;
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                visible: win.effectiveInstalledExpanded

                                Repeater {
                                    model: win.filteredInstalledItems
                                    delegate: AppRow {}
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 50
                                    radius: 10
                                    color: win.cardBg
                                    border.color: win.borderColor
                                    border.width: 1
                                    visible: !win.searchActive && win.filteredInstalledItems.length === 0

                                    Text {
                                        anchors.centerIn: parent
                                        text: "No installed apps yet. Drop a .tar.gz, .AppImage, or .deb here."
                                        color: win.textSecondary
                                        width: Math.min(parent.width - 24, 420)
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }

                        // Section 2: System & Built-in (collapsed by default)
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: !win.searchActive || win.filteredSystemItems.length > 0

                            SectionHeader {
                                id: systemHeader
                                title: "System & Built-in"
                                count: win.filteredSystemItems.length
                                expanded: win.effectiveSystemExpanded
                                onToggled: {
                                    if (!win.searchActive) win.systemSectionExpanded = !win.systemSectionExpanded;
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                visible: win.effectiveSystemExpanded

                                Repeater {
                                    model: win.filteredSystemItems
                                    delegate: AppRow {}
                                }

                                Text {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 6
                                    visible: !win.searchActive && win.filteredSystemItems.length === 0
                                    text: "No system or built-in apps found."
                                    color: win.textSecondary
                                    horizontalAlignment: Text.AlignHCenter
                                    font.pixelSize: 11
                                }
                            }
                        }

                        // Empty search state across both sections
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 68
                            radius: 10
                            color: win.cardBg
                            border.color: win.borderColor
                            border.width: 1
                            visible: win.searchActive && win.filteredInstalledItems.length === 0 && win.filteredSystemItems.length === 0

                            Text {
                                anchors.centerIn: parent
                                text: "No apps match \"" + win.searchQuery.trim() + "\"."
                                color: win.textSecondary
                                font.pixelSize: 12
                            }
                        }
                    }
                }
            }
        }

        // Drag-and-drop overlay on Applications window (opens confirm only; never moves/modifies originals)
        DropArea {
            id: appsDropArea
            anchors.fill: mainContent
            enabled: typeof bridge !== "undefined" && bridge.state === "apps" && !uninstallModal.visible && !win.fileChooserOpen
            property bool dragActive: false
            property bool dragValid: false
            property string dragHint: ""

            function inspectDrag(dragObj) {
                var urls = dragObj && dragObj.urls ? dragObj.urls : [];
                if (urls.length === 0) {
                    dragValid = false;
                    dragHint = "Drop a .deb, .tar.*, or .AppImage file";
                    return;
                }
                if (urls.length > 1) {
                    dragValid = false;
                    dragHint = "Drop only one package file at a time";
                    return;
                }
                var u = urls[0].toString();
                if (typeof bridge !== "undefined" && bridge.isInstallablePackage(u)) {
                    dragValid = true;
                    dragHint = "Drop to open installer confirmation";
                } else {
                    dragValid = false;
                    dragHint = "Only .deb, .tar.*, or .AppImage files can be installed";
                }
            }

            onEntered: function(drag) {
                dragActive = true;
                inspectDrag(drag);
                drag.accept(Qt.CopyAction);
            }
            onPositionChanged: function(drag) {
                dragActive = true;
                inspectDrag(drag);
                drag.accept(Qt.CopyAction);
            }
            onExited: {
                dragActive = false;
                dragValid = false;
                dragHint = "";
            }
            onDropped: function(drop) {
                dragActive = false;
                dragValid = false;
                dragHint = "";
                if (typeof bridge !== "undefined") {
                    drop.accept(Qt.CopyAction);
                    bridge.handleDroppedUrls(drop.urls);
                }
            }
        }

        Rectangle {
            anchors.fill: mainContent
            visible: appsDropArea.dragActive
            radius: 12
            color: appsDropArea.dragValid ? win.acc.selected_tint : win.dangerBg
            border.color: appsDropArea.dragValid ? win.accentColor : win.dangerColor
            border.width: 2
            z: 50

            Column {
                anchors.centerIn: parent
                spacing: 6
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: appsDropArea.dragValid ? "Drop Package Here" : "Cannot Install Dropped Item"
                    color: appsDropArea.dragValid ? win.textPrimary : win.dangerColor
                    font.family: "Inter"
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: appsDropArea.dragHint
                    color: win.textSecondary
                    font.family: "Inter"
                    font.pixelSize: 12
                }
            }
        }

        // Inline uninstall confirmation modal (focus starts on Cancel and stays trapped)
        Rectangle {
            id: uninstallModal
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, 0.45)
            radius: 14
            visible: typeof bridge !== "undefined" && bridge.confirmUninstallId.length > 0
            onVisibleChanged: {
                if (visible) {
                    Qt.callLater(function() { uninstallCancelBtn.forceActiveFocus(); });
                }
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
            }

            Rectangle {
                anchors.centerIn: parent
                width: 340
                implicitHeight: cuCol.implicitHeight + 32
                radius: 12
                color: win.bgSurface
                border.color: win.borderColor
                border.width: 1

                ColumnLayout {
                    id: cuCol
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12
                    Text {
                        text: typeof bridge !== "undefined"
                              ? (bridge.confirmUninstallBlocked ? ("Cannot Uninstall " + bridge.confirmUninstallName) : ("Uninstall " + bridge.confirmUninstallName + "?"))
                              : ""
                        color: win.textPrimary; font.pixelSize: 15; font.weight: Font.DemiBold; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                    Text {
                        text: typeof bridge !== "undefined" && bridge.confirmUninstallReason.length > 0
                              ? bridge.confirmUninstallReason
                              : "Only files added by Tinexus App Installer will be removed."
                        color: (typeof bridge !== "undefined" && bridge.confirmUninstallBlocked) ? win.dangerColor : win.textSecondary
                        font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        visible: typeof bridge !== "undefined" && bridge.confirmUninstallPackages.length > 0
                        radius: 8
                        color: bridge && bridge.confirmUninstallBlocked ? win.dangerBg : win.cardBg
                        border.color: bridge && bridge.confirmUninstallBlocked ? win.dangerColor : win.borderColor
                        border.width: 1
                        implicitHeight: pkgListText.implicitHeight + 14
                        Text {
                            id: pkgListText
                            anchors.fill: parent
                            anchors.margins: 7
                            wrapMode: Text.WordWrap
                            color: win.textPrimary
                            font.pixelSize: 11
                            text: (typeof bridge !== "undefined" && bridge.confirmUninstallPackages.length > 0)
                                  ? ("Packages to remove: " + bridge.confirmUninstallPackages.join(", "))
                                  : ""
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        ActionBtn {
                            id: uninstallCancelBtn
                            text: "Cancel"
                            navGroup: [uninstallCancelBtn, uninstallConfirmBtn]
                            KeyNavigation.tab: (uninstallConfirmBtn.visible && uninstallConfirmBtn.enabled) ? uninstallConfirmBtn : uninstallCancelBtn
                            KeyNavigation.backtab: (uninstallConfirmBtn.visible && uninstallConfirmBtn.enabled) ? uninstallConfirmBtn : uninstallCancelBtn
                            onClicked: bridge.cancelUninstallConfirm()
                        }
                        ActionBtn {
                            id: uninstallConfirmBtn
                            visible: typeof bridge === "undefined" || !bridge.confirmUninstallBlocked
                            enabled: typeof bridge === "undefined" || (!bridge.confirmUninstallSimulating && !bridge.confirmUninstallBlocked)
                            variant: "danger"
                            text: (typeof bridge !== "undefined" && bridge.confirmUninstallSimulating) ? "Checking…" : "Uninstall"
                            navGroup: [uninstallCancelBtn, uninstallConfirmBtn]
                            KeyNavigation.tab: uninstallCancelBtn
                            KeyNavigation.backtab: uninstallCancelBtn
                            onClicked: bridge.confirmUninstall()
                        }
                    }
                }
            }
        }
    }

    WindowResizeEdges {
        targetWindow: win
    }
}
