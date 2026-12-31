// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import tinexus.terminal
import "../../common/qml"

Window {
    id: root
    property var tabs: []
    property int activeTabIndex: -1
    property bool menuOpen: false
    property real menuX: 0
    property real menuY: 0
    property bool searchOpen: false
    property bool searchCaseSensitive: false
    property real bellOpacity: 0.0

    readonly property var activeTab: (activeTabIndex >= 0 && activeTabIndex < tabs.length) ? tabs[activeTabIndex] : null
    readonly property var activeBridge: activeTab ? activeTab.bridge : null
    readonly property var activeCanvas: activeTab ? activeTab.canvas : null
    readonly property bool isDark: activeBridge ? activeBridge.darkMode : true
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, activeBridge ? activeBridge.accentIndex : 0)
    readonly property bool shellExited: activeBridge ? !activeBridge.shellRunning : false
    readonly property bool reduceMotion: (activeBridge && activeBridge.reducedMotion === true)
    readonly property int defaultFontPt: activeBridge ? activeBridge.defaultFontSize : 10
    readonly property bool isZoomed: activeBridge ? (activeBridge.fontSize !== root.defaultFontPt) : false
    readonly property bool multiTab: root.tabs.length > 1

    width: 900
    height: 560
    minimumWidth: 420
    minimumHeight: 260
    visible: true
    title: root.activeBridge ? root.activeBridge.windowTitle : "Terminal"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint

    function alphaCol(hex, alpha) {
        const c = Qt.color(hex);
        return Qt.rgba(c.r, c.g, c.b, alpha);
    }

    function syncFocusState() {
        const focused = root.active && root.visibility !== Window.Minimized;
        for (let i = 0; i < root.tabs.length; ++i) {
            if (root.tabs[i] && root.tabs[i].bridge) {
                root.tabs[i].bridge.setActiveFocus(focused && i === root.activeTabIndex);
            }
        }
    }

    function shortTabTitle(raw) {
        if (!raw || raw.length === 0 || raw === "Tinexus Terminal") return "Terminal";
        return raw;
    }

    function refreshTabsModel() {
        tabsModel.clear();
        for (let i = 0; i < root.tabs.length; ++i) {
            const t = root.tabs[i];
            const raw = (t && t.bridge) ? t.bridge.windowTitle : "";
            tabsModel.append({
                tabIdx: i,
                tabTitle: root.shortTabTitle(raw),
                running: (t && t.bridge) ? t.bridge.shellRunning : false
            });
        }
    }

    function indexOfTab(item) {
        for (let i = 0; i < root.tabs.length; ++i) {
            if (root.tabs[i] === item) return i;
        }
        return -1;
    }

    function ensureTabVisible(idx) {
        Qt.callLater(function() {
            if (!tabFlick || !tabBarRow || idx < 0) return;
            const maxX = Math.max(0, tabFlick.contentWidth - tabFlick.width);
            if (maxX <= 0) {
                tabFlick.contentX = 0;
                return;
            }
            const child = tabRepeater.itemAt(idx);
            if (!child) return;
            const left = child.x;
            const right = child.x + child.width;
            if (left < tabFlick.contentX) {
                tabFlick.contentX = Math.max(0, left - 4);
            } else if (right > tabFlick.contentX + tabFlick.width) {
                tabFlick.contentX = Math.min(maxX, right - tabFlick.width + 4);
            }
        });
    }

    function createTab(workingDir) {
        if (root.activeBridge) {
            root.activeBridge.prepareNextTabDir(workingDir || "");
        }
        const obj = tabComponent.createObject(tabHost, {});
        if (!obj) return;
        const next = root.tabs.slice();
        next.push(obj);
        root.tabs = next;
        root.activeTabIndex = next.length - 1;
        root.refreshTabsModel();
        root.syncFocusState();
        root.ensureTabVisible(root.activeTabIndex);
        if (obj.canvas) {
            obj.canvas.forceActiveFocus();
        }
    }

    function selectTab(idx) {
        if (idx < 0 || idx >= root.tabs.length) return;
        root.activeTabIndex = idx;
        root.syncFocusState();
        root.ensureTabVisible(idx);
        if (root.searchOpen && searchInput.text.length > 0 && root.activeBridge) {
            root.activeBridge.search(searchInput.text, root.searchCaseSensitive);
        }
        if (root.activeCanvas && !root.searchOpen) {
            root.activeCanvas.forceActiveFocus();
        }
    }

    function closeTab(idx) {
        if (idx < 0 || idx >= root.tabs.length) return;
        if (root.tabs.length === 1) {
            root.close();
            return;
        }
        const removed = root.tabs[idx];
        const next = root.tabs.slice();
        next.splice(idx, 1);
        root.tabs = next;
        if (removed) {
            removed.destroy();
        }
        if (root.activeTabIndex >= next.length) {
            root.activeTabIndex = next.length - 1;
        }
        root.refreshTabsModel();
        root.syncFocusState();
        if (root.activeCanvas) {
            root.activeCanvas.forceActiveFocus();
        }
    }

    function openSettings(tabIdx) {
        settingsModal.openToTab(tabIdx || 0);
    }

    function openContextMenu(x, y) {
        const maxX = Math.max(8, canvasHost.width - ctxMenu.width - 8);
        const maxY = Math.max(8, canvasHost.height - ctxMenu.height - 8);
        root.menuX = Math.max(8, Math.min(maxX, x));
        root.menuY = Math.max(8, Math.min(maxY, y));
        root.menuOpen = true;
    }

    function closeContextMenu() {
        root.menuOpen = false;
        if (root.activeCanvas) {
            root.activeCanvas.forceActiveFocus();
        }
    }

    function openSearch() {
        root.searchOpen = true;
        searchInput.forceActiveFocus();
        searchInput.selectAll();
    }

    function closeSearch() {
        root.searchOpen = false;
        if (root.activeBridge) {
            root.activeBridge.clearSearch();
        }
        if (root.activeCanvas) {
            root.activeCanvas.forceActiveFocus();
        }
    }

    onActiveChanged: syncFocusState()
    onVisibilityChanged: syncFocusState()
    Component.onCompleted: createTab("")
    Component.onDestruction: {
        for (let i = 0; i < root.tabs.length; ++i) {
            if (root.tabs[i]) root.tabs[i].destroy();
        }
        root.tabs = [];
    }

    ListModel {
        id: tabsModel
    }

    ListModel {
        id: menuModel
        ListElement { isSep: false; label: "Copy"; shortcut: "Ctrl+Shift+C"; actionId: "copy" }
        ListElement { isSep: false; label: "Paste"; shortcut: "Ctrl+Shift+V"; actionId: "paste" }
        ListElement { isSep: false; label: "Select All"; shortcut: ""; actionId: "selectAll" }
        ListElement { isSep: true; label: ""; shortcut: ""; actionId: "" }
        ListElement { isSep: false; label: "Find"; shortcut: "Ctrl+Shift+F"; actionId: "find" }
        ListElement { isSep: false; label: "Clear Scrollback"; shortcut: "Ctrl+Shift+K"; actionId: "clear" }
        ListElement { isSep: true; label: ""; shortcut: ""; actionId: "" }
        ListElement { isSep: false; label: "Zoom In"; shortcut: "Ctrl++"; actionId: "zoomIn" }
        ListElement { isSep: false; label: "Zoom Out"; shortcut: "Ctrl+-"; actionId: "zoomOut" }
        ListElement { isSep: false; label: "Reset Zoom"; shortcut: "Ctrl+0"; actionId: "zoomReset" }
        ListElement { isSep: true; label: ""; shortcut: ""; actionId: "" }
        ListElement { isSep: false; label: "New Tab"; shortcut: "Ctrl+Shift+T"; actionId: "newTab" }
        ListElement { isSep: false; label: "New Window"; shortcut: "Ctrl+Shift+N"; actionId: "newWin" }
        ListElement { isSep: true; label: ""; shortcut: ""; actionId: "" }
        ListElement { isSep: false; label: "Settings"; shortcut: "Ctrl+,"; actionId: "settings" }
        ListElement { isSep: false; label: "About Terminal"; shortcut: ""; actionId: "about" }
    }

    Component {
        id: tabComponent
        Item {
            id: tabItem
            readonly property bool isCurrent: root.activeTab === tabItem
            readonly property alias bridge: termBridge
            readonly property alias canvas: termCanvas
            anchors.fill: parent
            visible: tabItem.isCurrent

            TerminalBridge {
                id: termBridge
            }

            TerminalCanvas {
                id: termCanvas
                anchors.fill: parent
                bridge: termBridge
                focus: tabItem.isCurrent
            }

            Connections {
                target: termBridge
                function onWindowTitleChanged() {
                    root.refreshTabsModel();
                }
                function onShellStateChanged() {
                    root.refreshTabsModel();
                }
                function onChildExited() {
                    // Normal exit (`exit` / Ctrl+D) closes the tab or window immediately.
                    // Non-zero exit keeps the tab open with Restart/Close so errors stay readable.
                    if (termBridge.exitCode <= 0) {
                        const idx = root.indexOfTab(tabItem);
                        if (idx >= 0) {
                            Qt.callLater(function() {
                                const curIdx = root.indexOfTab(tabItem);
                                if (curIdx >= 0 && !termBridge.shellRunning) {
                                    root.closeTab(curIdx);
                                }
                            });
                        }
                    }
                }
                function onBellRang() {
                    if (tabItem.isCurrent) bellAnim.restart();
                }
            }

            Connections {
                target: termCanvas
                function onContextMenuRequested(x, y) {
                    root.openContextMenu(x, y);
                }
                function onSearchRequested() {
                    root.openSearch();
                }
                function onNewTabRequested() {
                    root.createTab(termBridge.currentDir);
                }
                function onCloseTabRequested() {
                    root.closeTab(root.activeTabIndex);
                }
                function onNextTabRequested() {
                    if (root.tabs.length > 1) {
                        root.selectTab((root.activeTabIndex + 1) % root.tabs.length);
                    }
                }
                function onPrevTabRequested() {
                    if (root.tabs.length > 1) {
                        root.selectTab((root.activeTabIndex - 1 + root.tabs.length) % root.tabs.length);
                    }
                }
                function onSettingsRequested() {
                    root.openSettings(0);
                }
            }
        }
    }

    SequentialAnimation {
        id: bellAnim
        NumberAnimation { target: root; property: "bellOpacity"; from: 0.0; to: 0.12; duration: root.reduceMotion ? 0 : 55; easing.type: Easing.OutQuad }
        NumberAnimation { target: root; property: "bellOpacity"; from: 0.12; to: 0.0; duration: root.reduceMotion ? 160 : 220; easing.type: Easing.OutCubic }
    }

    RoundedWindowFrame {
        id: windowFrame
        cornerRadius: 12
        isSharp: root.visibility === Window.Maximized || root.visibility === Window.FullScreen
        fillColor: root.alphaCol(root.pal.bgCanvas,
                                 root.activeBridge ? root.activeBridge.windowOpacity : 1.0)
        borderColor: root.active
                     ? root.alphaCol(root.acc.primary, root.isDark ? 0.55 : 0.45)
                     : root.pal.borderHairline
        borderWidth: windowFrame.isSharp ? 0 : 1
        Behavior on borderColor { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

        // Seamless Modern Header Bar (uses Theme.qml ssdTitleBg: warm stone in Light, warm charcoal in Dark)
        Rectangle {
            id: headerBar
            width: parent.width
            height: 40
            color: root.alphaCol(root.pal.ssdTitleBg,
                                 Math.max(0.88, root.activeBridge ? root.activeBridge.windowOpacity : 1.0))
            anchors.top: parent.top

            DragHandler {
                target: null
                onActiveChanged: if (active) root.startSystemMove()
            }

            // Minimal Prompt Glyph (left accent in single-tab mode)
            Item {
                id: brandGlyph
                width: 22
                height: 22
                visible: !root.multiTab
                anchors {
                    left: parent.left
                    leftMargin: 14
                    verticalCenter: parent.verticalCenter
                }

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: root.acc.selected_tint
                    border.color: root.alphaCol(root.acc.primary, 0.28)
                    border.width: 1
                }

                Text {
                    anchors.centerIn: parent
                    text: ">_"
                    color: root.acc.primary
                    font {
                        family: "JetBrains Mono"
                        pixelSize: 9
                        weight: Font.Bold
                    }
                }
            }

            // Scrollable Integrated Tab Strip (only visible with 2+ tabs)
            Item {
                id: tabBarContainer
                visible: root.multiTab
                height: 30
                readonly property bool overflowing: tabFlick.contentWidth > tabFlick.width + 1
                anchors {
                    left: parent.left
                    leftMargin: 8
                    right: rightHeaderActions.left
                    rightMargin: 6
                    verticalCenter: parent.verticalCenter
                }

                // Left scroll button (only when tabs overflow)
                Rectangle {
                    id: tabScrollLeftBtn
                    visible: tabBarContainer.overflowing && tabFlick.contentX > 1
                    width: 20
                    height: 26
                    radius: 6
                    color: scrollLeftHover.containsMouse ? root.pal.hoverFill : "transparent"
                    anchors {
                        left: parent.left
                        verticalCenter: parent.verticalCenter
                    }
                    z: 3
                    Accessible.role: Accessible.Button
                    Accessible.name: "Scroll tabs left"

                    Text {
                        anchors.centerIn: parent
                        text: "‹"
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 16 }
                    }

                    MouseArea {
                        id: scrollLeftHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: tabFlick.contentX = Math.max(0, tabFlick.contentX - 180)
                    }
                }

                Flickable {
                    id: tabFlick
                    clip: true
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    contentWidth: tabBarRow.implicitWidth
                    contentHeight: height
                    anchors {
                        top: parent.top
                        bottom: parent.bottom
                        left: tabScrollLeftBtn.visible ? tabScrollLeftBtn.right : parent.left
                        right: tabScrollRightBtn.visible ? tabScrollRightBtn.left : parent.right
                        leftMargin: 2
                        rightMargin: 2
                    }

                    Behavior on contentX {
                        NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                    }

                    WheelHandler {
                        target: null
                        blocking: true
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: function(event) {
                            const maxX = Math.max(0, tabFlick.contentWidth - tabFlick.width);
                            if (maxX <= 0) {
                                event.accepted = false;
                                return;
                            }
                            const dy = (event.pixelDelta && event.pixelDelta.y !== 0)
                                       ? event.pixelDelta.y
                                       : (event.angleDelta ? event.angleDelta.y * 0.5 : 0);
                            const dx = (event.pixelDelta && event.pixelDelta.x !== 0)
                                       ? event.pixelDelta.x
                                       : (event.angleDelta ? event.angleDelta.x * 0.5 : 0);
                            const d = Math.abs(dx) >= Math.abs(dy) ? dx : dy;
                            if (d !== 0) {
                                tabFlick.contentX = Math.max(0, Math.min(maxX, tabFlick.contentX - d));
                                event.accepted = true;
                            } else {
                                event.accepted = false;
                            }
                        }
                    }

                    Row {
                        id: tabBarRow
                        spacing: 4
                        anchors.verticalCenter: parent.verticalCenter

                        Repeater {
                            id: tabRepeater
                            model: tabsModel
                            delegate: Rectangle {
                                id: tabPill
                                required property int tabIdx
                                required property string tabTitle
                                required property bool running
                                readonly property bool isSel: tabPill.tabIdx === root.activeTabIndex
                                readonly property real fitW: (tabFlick.width - (Math.max(1, root.tabs.length) - 1) * 4) / Math.max(1, root.tabs.length)
                                width: Math.max(116, Math.min(200, fitW))
                                height: 28
                                radius: 8
                                color: tabPill.isSel
                                       ? root.pal.bgCanvas
                                       : (tabMouse.containsMouse ? root.pal.hoverFill : "transparent")
                                border.color: tabPill.isSel ? root.pal.borderHairline : "transparent"
                                border.width: tabPill.isSel ? 1 : 0

                                Rectangle {
                                    visible: tabPill.isSel
                                    width: 18
                                    height: 2
                                    radius: 1
                                    color: root.acc.primary
                                    anchors {
                                        bottom: parent.bottom
                                        bottomMargin: 1
                                        horizontalCenter: parent.horizontalCenter
                                    }
                                }

                                Text {
                                    text: tabPill.tabTitle
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    color: tabPill.isSel ? root.pal.textPrimary : root.pal.textSecondary
                                    font {
                                        family: "Inter"
                                        pixelSize: 12
                                        weight: tabPill.isSel ? Font.Medium : Font.Normal
                                    }
                                    anchors {
                                        left: parent.left
                                        leftMargin: 10
                                        right: tabCloseBtn.left
                                        rightMargin: 4
                                        verticalCenter: parent.verticalCenter
                                    }
                                }

                                MouseArea {
                                    id: tabMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.selectTab(tabPill.tabIdx)
                                }

                                Rectangle {
                                    id: tabCloseBtn
                                    width: 18
                                    height: 18
                                    radius: 9
                                    visible: tabPill.isSel || tabMouse.containsMouse || closeTabMouse.containsMouse
                                    color: closeTabMouse.containsMouse ? root.pal.hoverFill : "transparent"
                                    z: 2
                                    Accessible.role: Accessible.Button
                                    Accessible.name: "Close tab"
                                    anchors {
                                        right: parent.right
                                        rightMargin: 5
                                        verticalCenter: parent.verticalCenter
                                    }

                                    Text {
                                        anchors.centerIn: parent
                                        text: "×"
                                        color: root.pal.textSecondary
                                        font { family: "Inter"; pixelSize: 13 }
                                    }

                                    MouseArea {
                                        id: closeTabMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.closeTab(tabPill.tabIdx)
                                    }
                                }
                            }
                        }
                    }
                }

                // Right scroll button (only when tabs overflow)
                Rectangle {
                    id: tabScrollRightBtn
                    visible: tabBarContainer.overflowing && (tabFlick.contentX + tabFlick.width < tabFlick.contentWidth - 1)
                    width: 20
                    height: 26
                    radius: 6
                    color: scrollRightHover.containsMouse ? root.pal.hoverFill : "transparent"
                    anchors {
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                    }
                    z: 3
                    Accessible.role: Accessible.Button
                    Accessible.name: "Scroll tabs right"

                    Text {
                        anchors.centerIn: parent
                        text: "›"
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 16 }
                    }

                    MouseArea {
                        id: scrollRightHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: tabFlick.contentX = Math.min(Math.max(0, tabFlick.contentWidth - tabFlick.width), tabFlick.contentX + 180)
                    }
                }
            }

            // Centered Live Title (single-tab mode only)
            Text {
                visible: !root.multiTab
                text: root.shortTabTitle(root.activeBridge ? root.activeBridge.windowTitle : "")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignHCenter
                color: root.pal.textPrimary
                font {
                    family: "Inter"
                    pixelSize: 12
                    weight: Font.Medium
                }
                anchors {
                    left: brandGlyph.right
                    leftMargin: 12
                    right: rightHeaderActions.left
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }
            }

            // Right Header Actions (Zoom Pill only when zoomed, Search, New Tab, Window Controls)
            Row {
                id: rightHeaderActions
                spacing: 4
                z: 5
                anchors {
                    right: parent.right
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }

                // Zoom Indicator (hidden at default size; click to reset)
                Rectangle {
                    visible: root.isZoomed
                    width: zoomText.implicitWidth + 12
                    height: 22
                    radius: 6
                    color: zoomHover.containsMouse ? root.pal.hoverFill : root.acc.selected_tint
                    border.color: root.alphaCol(root.acc.primary, 0.30)
                    border.width: 1
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: Accessible.Button
                    Accessible.name: "Reset zoom"

                    Text {
                        id: zoomText
                        anchors.centerIn: parent
                        text: root.activeBridge ? (root.activeBridge.fontSize + "pt") : ""
                        textFormat: Text.PlainText
                        color: root.acc.primary
                        font { family: "JetBrains Mono"; pixelSize: 10; weight: Font.Medium }
                    }

                    MouseArea {
                        id: zoomHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.activeBridge) root.activeBridge.zoomReset();
                            if (root.activeCanvas) root.activeCanvas.forceActiveFocus();
                        }
                    }
                }

                // Search Button (Ctrl+Shift+F)
                Rectangle {
                    width: 26
                    height: 26
                    radius: 7
                    color: (root.searchOpen || searchBtnHover.containsMouse) ? root.pal.hoverFill : "transparent"
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: Accessible.Button
                    Accessible.name: "Search terminal"

                    // Minimal vector magnifier
                    Item {
                        width: 12
                        height: 12
                        anchors.centerIn: parent
                        Rectangle {
                            width: 8
                            height: 8
                            radius: 4
                            color: "transparent"
                            border.color: root.searchOpen ? root.acc.primary : root.pal.textSecondary
                            border.width: 1.4
                            x: 1
                            y: 1
                        }
                        Rectangle {
                            width: 4.5
                            height: 1.4
                            radius: 0.7
                            color: root.searchOpen ? root.acc.primary : root.pal.textSecondary
                            rotation: 45
                            x: 7.5
                            y: 8.5
                        }
                    }

                    MouseArea {
                        id: searchBtnHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.searchOpen) root.closeSearch();
                            else root.openSearch();
                        }
                    }
                }

                // New Tab Button (Ctrl+Shift+T)
                Rectangle {
                    width: 26
                    height: 26
                    radius: 7
                    color: newTabHover.containsMouse ? root.pal.hoverFill : "transparent"
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: Accessible.Button
                    Accessible.name: "New tab"

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 16; weight: Font.Normal }
                    }

                    MouseArea {
                        id: newTabHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.createTab(root.activeBridge ? root.activeBridge.currentDir : "")
                    }
                }

                // Settings Gear Button (Ctrl+,)
                Rectangle {
                    width: 26
                    height: 26
                    radius: 7
                    color: (settingsModal.open || settingsBtnHover.containsMouse) ? root.pal.hoverFill : "transparent"
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: Accessible.Button
                    Accessible.name: "Terminal settings"

                    Item {
                        width: 14
                        height: 14
                        anchors.centerIn: parent
                        readonly property color gearCol: settingsModal.open ? root.acc.primary : root.pal.textSecondary

                        Repeater {
                            model: 4
                            delegate: Rectangle {
                                required property int index
                                width: 2.2
                                height: 13
                                radius: 1.1
                                color: parent.gearCol
                                anchors.centerIn: parent
                                rotation: index * 45
                            }
                        }

                        Rectangle {
                            width: 9.5
                            height: 9.5
                            radius: 4.75
                            color: parent.gearCol
                            anchors.centerIn: parent
                        }

                        Rectangle {
                            width: 4.6
                            height: 4.6
                            radius: 2.3
                            color: root.pal.ssdTitleBg
                            anchors.centerIn: parent
                        }
                    }

                    MouseArea {
                        id: settingsBtnHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (settingsModal.open) settingsModal.dismiss();
                            else root.openSettings(0);
                        }
                    }
                }

                Item {
                    width: 4
                    height: 1
                }

                WindowControls {
                    id: windowControls
                    targetWindow: root
                    isDark: root.isDark
                    accentIndex: root.activeBridge ? root.activeBridge.accentIndex : 0
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            // Ultra-subtle hairline divider
            Rectangle {
                height: 1
                color: root.pal.borderHairline
                opacity: root.multiTab ? 1.0 : 0.65
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
            }
        }

        // Terminal Canvas Host
        Item {
            id: canvasHost
            anchors {
                top: headerBar.bottom
                bottom: parent.bottom
                left: parent.left
                right: parent.right
                leftMargin: 2
                rightMargin: 2
                bottomMargin: 2
            }

            Item {
                id: tabHost
                anchors.fill: parent
            }

            // Subtle scrollback indicator line at top edge when scrolled up
            Rectangle {
                height: 2
                color: root.acc.primary
                opacity: (root.activeBridge && root.activeBridge.scrollOffset > 0) ? 0.65 : 0.0
                visible: opacity > 0.01
                z: 12
                Behavior on opacity { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
                anchors {
                    top: parent.top
                    left: parent.left
                    right: parent.right
                }
            }

            // Visual Bell Overlay
            Rectangle {
                anchors.fill: parent
                color: root.acc.primary
                opacity: root.bellOpacity
                visible: opacity > 0.005
                z: 10
            }

            // Floating Scrollback Search Bar (Ctrl+Shift+F)
            Rectangle {
                id: searchBar
                width: 320
                height: 38
                radius: 11
                color: root.isDark ? root.pal.bgCard : root.pal.bgSidebar
                border.color: searchInput.activeFocus ? root.acc.primary : root.pal.borderHairline
                border.width: 1
                visible: root.searchOpen
                z: 25
                anchors {
                    top: parent.top
                    topMargin: 10
                    right: parent.right
                    rightMargin: 14
                }

                Row {
                    spacing: 6
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        leftMargin: 12
                        rightMargin: 8
                    }

                    Item {
                        width: 142
                        height: 22
                        anchors.verticalCenter: parent.verticalCenter

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "Search..."
                            color: root.pal.textDisabled
                            visible: searchInput.text.length === 0
                            font { family: "Inter"; pixelSize: 12 }
                        }

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            color: root.pal.textPrimary
                            selectionColor: root.acc.primary
                            clip: true
                            font { family: "Inter"; pixelSize: 12 }
                            onTextChanged: {
                                if (root.activeBridge) {
                                    root.activeBridge.search(text, root.searchCaseSensitive);
                                }
                            }
                            Keys.onReturnPressed: {
                                if (root.activeBridge) root.activeBridge.prevSearchMatch();
                            }
                            Keys.onEscapePressed: root.closeSearch()
                        }
                    }

                    Text {
                        width: 44
                        horizontalAlignment: Text.AlignRight
                        text: (root.activeBridge && root.activeBridge.searchMatchCount > 0)
                              ? ((root.activeBridge.searchCurrentIndex + 1) + "/" + root.activeBridge.searchMatchCount)
                              : (searchInput.text.length > 0 ? "0/0" : "")
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font { family: "JetBrains Mono"; pixelSize: 10 }
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Rectangle {
                        width: 24
                        height: 24
                        radius: 6
                        color: root.searchCaseSensitive ? root.acc.selected_tint : (caseMouse.containsMouse ? root.pal.hoverFill : "transparent")
                        border.color: root.searchCaseSensitive ? root.acc.primary : "transparent"
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            anchors.centerIn: parent
                            text: "Aa"
                            color: root.searchCaseSensitive ? root.acc.primary : root.pal.textSecondary
                            font { family: "Inter"; pixelSize: 10; weight: Font.Medium }
                        }
                        MouseArea {
                            id: caseMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.searchCaseSensitive = !root.searchCaseSensitive;
                                if (root.activeBridge) root.activeBridge.search(searchInput.text, root.searchCaseSensitive);
                            }
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 24
                        radius: 6
                        color: prevMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.centerIn: parent; text: "↑"; color: root.pal.textPrimary; font { pixelSize: 12 } }
                        MouseArea {
                            id: prevMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.activeBridge) root.activeBridge.prevSearchMatch()
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 24
                        radius: 6
                        color: nextMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.centerIn: parent; text: "↓"; color: root.pal.textPrimary; font { pixelSize: 12 } }
                        MouseArea {
                            id: nextMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.activeBridge) root.activeBridge.nextSearchMatch()
                        }
                    }

                    Rectangle {
                        width: 22
                        height: 24
                        radius: 6
                        color: closeSearchMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.centerIn: parent; text: "×"; color: root.pal.textSecondary; font { pixelSize: 14 } }
                        MouseArea {
                            id: closeSearchMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: root.closeSearch()
                        }
                    }
                }
            }

            // Sleek Scrollback Track & Draggable Thumb
            Item {
                id: scrollTrack
                readonly property int sbSize: root.activeBridge ? root.activeBridge.scrollbackSize : 0
                readonly property int sbOff: root.activeBridge ? root.activeBridge.scrollOffset : 0
                readonly property int viewRows: root.activeBridge ? root.activeBridge.rows : 24
                readonly property real totalLines: Math.max(1, sbSize + viewRows)
                readonly property real thumbRatio: Math.max(0.08, Math.min(1.0, viewRows / totalLines))
                readonly property real thumbH: Math.max(26, height * thumbRatio)
                readonly property real scrollRangePx: Math.max(1, height - thumbH)
                readonly property real scrollFrac: sbSize > 0 ? (1.0 - (sbOff / sbSize)) : 1.0
                width: 10
                visible: sbSize > 0 && (sbOff > 0 || scrollHover.hovered || scrollDragArea.pressed)
                z: 15
                anchors {
                    top: parent.top
                    bottom: parent.bottom
                    right: parent.right
                    topMargin: 6
                    bottomMargin: 6
                    rightMargin: 2
                }

                HoverHandler { id: scrollHover }

                Rectangle {
                    width: (scrollHover.hovered || scrollDragArea.pressed) ? 5 : 3
                    height: scrollTrack.thumbH
                    radius: width * 0.5
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: scrollTrack.scrollFrac * scrollTrack.scrollRangePx
                    color: (scrollHover.hovered || scrollDragArea.pressed)
                           ? root.acc.primary
                           : (root.isDark ? Qt.rgba(1, 1, 1, 0.30) : Qt.rgba(0, 0, 0, 0.25))
                    Behavior on width { NumberAnimation { duration: 100 } }
                }

                MouseArea {
                    id: scrollDragArea
                    anchors.fill: parent
                    hoverEnabled: true

                    function applyY(my) {
                        if (!root.activeBridge || scrollTrack.sbSize <= 0) return;
                        const frac = Math.max(0.0, Math.min(1.0, (my - scrollTrack.thumbH * 0.5) / scrollTrack.scrollRangePx));
                        root.activeBridge.setScrollOffset(Math.round((1.0 - frac) * scrollTrack.sbSize));
                    }

                    onPressed: function(mouse) { applyY(mouse.y); }
                    onPositionChanged: function(mouse) { if (pressed) applyY(mouse.y); }
                }
            }

            // Floating Jump-to-Bottom Pill
            Rectangle {
                width: jumpRow.implicitWidth + 22
                height: 28
                radius: 14
                color: jumpHover.containsMouse ? root.pal.hoverFill : (root.isDark ? root.pal.bgCard : root.pal.bgSidebar)
                border.color: root.pal.borderHairline
                border.width: 1
                visible: root.activeBridge && root.activeBridge.scrollOffset > 0 && !root.shellExited
                z: 18
                Accessible.role: Accessible.Button
                Accessible.name: "Jump to latest output"
                anchors {
                    bottom: parent.bottom
                    bottomMargin: 14
                    horizontalCenter: parent.horizontalCenter
                }

                Row {
                    id: jumpRow
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        text: (root.activeBridge ? root.activeBridge.scrollOffset : 0) + " lines up"
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 11 }
                    }
                    Text {
                        text: "Jump to bottom ↓"
                        textFormat: Text.PlainText
                        color: root.acc.primary
                        font { family: "Inter"; pixelSize: 11; weight: Font.DemiBold }
                    }
                }

                MouseArea {
                    id: jumpHover
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (root.activeBridge) root.activeBridge.resetScroll();
                        if (root.activeCanvas) root.activeCanvas.forceActiveFocus();
                    }
                }
            }

            // Dismiss Scrim for Context Menu
            MouseArea {
                anchors.fill: parent
                visible: root.menuOpen
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                z: 28
                onPressed: root.closeContextMenu()
            }

            // Modern Grouped Right-Click Context Menu
            Rectangle {
                id: ctxMenu
                x: root.menuX
                y: root.menuY
                width: 212
                height: ctxCol.implicitHeight + 12
                radius: 11
                color: root.isDark ? root.pal.bgCard : root.pal.bgSidebar
                border.color: root.pal.borderHairline
                border.width: 1
                visible: root.menuOpen
                focus: root.menuOpen
                z: 30
                Keys.onEscapePressed: root.closeContextMenu()

                Column {
                    id: ctxCol
                    spacing: 2
                    anchors {
                        left: parent.left
                        right: parent.right
                        top: parent.top
                        margins: 6
                    }

                    Repeater {
                        model: menuModel

                        delegate: Item {
                            id: menuRow
                            required property bool isSep
                            required property string label
                            required property string shortcut
                            required property string actionId
                            readonly property bool itemEnabled: {
                                if (menuRow.isSep) return false;
                                if (menuRow.actionId === "copy") return root.activeCanvas ? root.activeCanvas.hasSelection : false;
                                if (menuRow.actionId === "paste") return root.activeBridge ? root.activeBridge.shellRunning : false;
                                if (menuRow.actionId === "zoomReset") return root.isZoomed;
                                return true;
                            }
                            width: ctxCol.width
                            height: menuRow.isSep ? 9 : 28

                            Rectangle {
                                visible: menuRow.isSep
                                height: 1
                                color: root.pal.borderHairline
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                    leftMargin: 8
                                    rightMargin: 8
                                    verticalCenter: parent.verticalCenter
                                }
                            }

                            Rectangle {
                                visible: !menuRow.isSep
                                anchors.fill: parent
                                radius: 7
                                color: (itemHover.containsMouse && menuRow.itemEnabled) ? root.pal.hoverFill : "transparent"
                                Accessible.role: Accessible.MenuItem
                                Accessible.name: menuRow.label

                                Text {
                                    text: menuRow.label
                                    textFormat: Text.PlainText
                                    color: menuRow.itemEnabled ? root.pal.textPrimary : root.pal.textDisabled
                                    font { family: "Inter"; pixelSize: 12 }
                                    anchors {
                                        left: parent.left
                                        leftMargin: 10
                                        verticalCenter: parent.verticalCenter
                                    }
                                }

                                Text {
                                    visible: menuRow.shortcut !== ""
                                    text: menuRow.shortcut
                                    textFormat: Text.PlainText
                                    color: root.pal.textSecondary
                                    font { family: "JetBrains Mono"; pixelSize: 10 }
                                    anchors {
                                        right: parent.right
                                        rightMargin: 10
                                        verticalCenter: parent.verticalCenter
                                    }
                                }

                                MouseArea {
                                    id: itemHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: menuRow.itemEnabled
                                    cursorShape: menuRow.itemEnabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        root.closeContextMenu();
                                        if (menuRow.actionId === "copy" && root.activeCanvas) root.activeCanvas.copySelection();
                                        else if (menuRow.actionId === "paste" && root.activeBridge) root.activeBridge.pasteFromClipboard(false);
                                        else if (menuRow.actionId === "selectAll" && root.activeCanvas) root.activeCanvas.selectAll();
                                        else if (menuRow.actionId === "find") root.openSearch();
                                        else if (menuRow.actionId === "clear") {
                                            if (root.activeBridge) root.activeBridge.clearScrollback();
                                            if (root.activeCanvas) root.activeCanvas.clearSelection();
                                        } else if (menuRow.actionId === "zoomIn" && root.activeBridge) root.activeBridge.zoomIn();
                                        else if (menuRow.actionId === "zoomOut" && root.activeBridge) root.activeBridge.zoomOut();
                                        else if (menuRow.actionId === "zoomReset" && root.activeBridge) root.activeBridge.zoomReset();
                                        else if (menuRow.actionId === "newTab") root.createTab(root.activeBridge ? root.activeBridge.currentDir : "");
                                        else if (menuRow.actionId === "newWin" && root.activeBridge) root.activeBridge.openNewWindow();
                                        else if (menuRow.actionId === "settings") root.openSettings(0);
                                        else if (menuRow.actionId === "about") root.openSettings(1);
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Error Exit Banner (only shown on non-zero exit; normal exit closes automatically)
            Rectangle {
                id: exitBanner
                width: exitRow.implicitWidth + 24
                height: 36
                radius: 18
                color: root.isDark ? root.pal.bgCard : root.pal.bgSidebar
                border.color: root.alphaCol(root.pal.error, 0.50)
                border.width: 1
                opacity: (root.shellExited && root.activeBridge && root.activeBridge.exitCode > 0) ? 1.0 : 0.0
                visible: opacity > 0.01
                z: 20
                Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                anchors {
                    top: parent.top
                    topMargin: 12
                    horizontalCenter: parent.horizontalCenter
                }

                Row {
                    id: exitRow
                    anchors.centerIn: parent
                    spacing: 10

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: (root.activeBridge && root.activeBridge.exitCode > 0)
                              ? qsTr("Exited with code %1").arg(root.activeBridge.exitCode)
                              : qsTr("Session exited")
                        textFormat: Text.PlainText
                        color: root.pal.error
                        font { family: "Inter"; pixelSize: 12; weight: Font.Medium }
                    }

                    Rectangle {
                        width: restartText.implicitWidth + 16
                        height: 24
                        radius: 12
                        color: restartArea.containsMouse ? root.pal.hoverFill : root.pal.bgCanvas
                        border.color: root.pal.borderHairline
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter
                        Accessible.role: Accessible.Button
                        Accessible.name: "Restart shell"

                        Text {
                            id: restartText
                            anchors.centerIn: parent
                            text: qsTr("Restart")
                            color: root.pal.textPrimary
                            font { family: "Inter"; pixelSize: 11; weight: Font.Medium }
                        }

                        MouseArea {
                            id: restartArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.activeCanvas) root.activeCanvas.clearSelection();
                                if (root.activeBridge) root.activeBridge.restartShell();
                                if (root.activeCanvas) root.activeCanvas.forceActiveFocus();
                            }
                        }
                    }

                    Rectangle {
                        width: closeText.implicitWidth + 16
                        height: 24
                        radius: 12
                        color: closeArea.containsMouse ? root.pal.hoverFill : root.pal.bgCanvas
                        border.color: root.pal.borderHairline
                        border.width: 1
                        anchors.verticalCenter: parent.verticalCenter
                        Accessible.role: Accessible.Button
                        Accessible.name: "Close tab"

                        Text {
                            id: closeText
                            anchors.centerIn: parent
                            text: qsTr("Close")
                            color: root.pal.textSecondary
                            font { family: "Inter"; pixelSize: 11; weight: Font.Medium }
                        }

                        MouseArea {
                            id: closeArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.closeTab(root.activeTabIndex)
                        }
                    }
                }
            }
        }

        // Settings & About Modal Overlay
        TerminalSettingsModal {
            id: settingsModal
            pal: root.pal
            acc: root.acc
            isDark: root.isDark
            bridge: root.activeBridge
            onClosed: {
                if (root.activeCanvas) root.activeCanvas.forceActiveFocus();
            }
        }
    }
}
