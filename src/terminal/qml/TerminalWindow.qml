// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import tinexus.terminal
import "../../common/qml"

Window {
    id: root
    width: 860
    height: 540
    minimumWidth: 400
    minimumHeight: 260
    visible: true
    title: root.activeBridge ? root.activeBridge.windowTitle : "Tinexus Terminal"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint

    property var tabs: []
    property int activeTabIndex: -1
    property int tabCounter: 0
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

    function syncFocusState() {
        const focused = root.active && root.visibility !== Window.Minimized;
        for (let i = 0; i < root.tabs.length; ++i) {
            if (root.tabs[i] && root.tabs[i].bridge) {
                root.tabs[i].bridge.setActiveFocus(focused && i === root.activeTabIndex);
            }
        }
    }

    function refreshTabsModel() {
        tabsModel.clear();
        for (let i = 0; i < root.tabs.length; ++i) {
            const t = root.tabs[i];
            tabsModel.append({
                tabIdx: i,
                tabTitle: (t && t.bridge && t.bridge.windowTitle) ? t.bridge.windowTitle : "Terminal",
                running: (t && t.bridge) ? t.bridge.shellRunning : false
            });
        }
    }

    function createTab(workingDir) {
        const obj = tabComponent.createObject(tabHost, {
            initialDir: workingDir || ""
        });
        if (!obj) return;
        const next = root.tabs.slice();
        next.push(obj);
        root.tabs = next;
        root.activeTabIndex = next.length - 1;
        root.refreshTabsModel();
        root.syncFocusState();
        if (obj.canvas) {
            obj.canvas.forceActiveFocus();
        }
    }

    function selectTab(idx) {
        if (idx < 0 || idx >= root.tabs.length) return;
        root.activeTabIndex = idx;
        root.syncFocusState();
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
        ListElement { label: "Copy"; shortcut: "Ctrl+Shift+C"; actionId: "copy" }
        ListElement { label: "Paste"; shortcut: "Ctrl+Shift+V"; actionId: "paste" }
        ListElement { label: "Select All"; shortcut: ""; actionId: "selectAll" }
        ListElement { label: "Find..."; shortcut: "Ctrl+Shift+F"; actionId: "find" }
        ListElement { label: "Clear Scrollback"; shortcut: "Ctrl+Shift+K"; actionId: "clear" }
        ListElement { label: "Reset Zoom"; shortcut: "Ctrl+0"; actionId: "zoomReset" }
        ListElement { label: "New Tab"; shortcut: "Ctrl+Shift+T"; actionId: "newTab" }
        ListElement { label: "New Window"; shortcut: "Ctrl+Shift+N"; actionId: "newWin" }
    }

    Component {
        id: tabComponent
        Item {
            id: tabItem
            property string initialDir: ""
            readonly property bool isCurrent: root.activeTab === tabItem
            readonly property alias bridge: termBridge
            readonly property alias canvas: termCanvas
            anchors.fill: parent
            visible: tabItem.isCurrent

            Component.onCompleted: {
                if (tabItem.initialDir.length > 0) {
                    termBridge.setWorkingDirectory(tabItem.initialDir);
                }
            }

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
            }
        }
    }

    SequentialAnimation {
        id: bellAnim
        NumberAnimation { target: root; property: "bellOpacity"; from: 0.0; to: 0.14; duration: 60; easing.type: Easing.OutQuad }
        NumberAnimation { target: root; property: "bellOpacity"; from: 0.14; to: 0.0; duration: 220; easing.type: Easing.OutCubic }
    }

    RoundedWindowFrame {
        id: windowFrame
        cornerRadius: 12
        isSharp: root.visibility === Window.Maximized || root.visibility === Window.FullScreen
        fillColor: Qt.rgba(root.pal.bgCanvas.r, root.pal.bgCanvas.g, root.pal.bgCanvas.b,
                           root.activeBridge ? root.activeBridge.windowOpacity : 1.0)
        borderColor: root.active ? root.acc.primary : root.pal.borderHairline
        Behavior on borderColor { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
        borderWidth: windowFrame.isSharp ? 0 : 1

        // Top CSD Header Bar
        Rectangle {
            id: headerBar
            width: parent.width
            height: 44
            color: root.pal.bgSidebar
            anchors.top: parent.top

            DragHandler {
                target: null
                onActiveChanged: if (active) root.startSystemMove()
            }

            // Monospace Shell Badge (left)
            Rectangle {
                id: shellBadge
                width: shellTagText.implicitWidth + 14
                height: 20
                radius: 6
                color: root.pal.hoverFill
                border.color: root.pal.borderHairline
                border.width: 1
                anchors {
                    left: parent.left
                    leftMargin: 14
                    verticalCenter: parent.verticalCenter
                }

                Text {
                    id: shellTagText
                    anchors.centerIn: parent
                    text: (!root.activeBridge || root.activeBridge.fontSize === 10)
                          ? "TTY"
                          : (root.activeBridge.fontSize + "pt")
                    textFormat: Text.PlainText
                    color: root.pal.textSecondary
                    font {
                        family: "JetBrains Mono"
                        pixelSize: 10
                        weight: Font.Medium
                    }
                }
            }

            // Dynamic Window Title (OSC 0/2)
            Text {
                text: root.activeBridge ? root.activeBridge.windowTitle : "Tinexus Terminal"
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                horizontalAlignment: Text.AlignHCenter
                color: root.pal.textPrimary
                font {
                    pixelSize: 13
                    weight: Font.DemiBold
                    family: "Inter"
                }
                anchors {
                    left: shellBadge.right
                    leftMargin: 12
                    right: newTabBtn.left
                    rightMargin: 8
                    verticalCenter: parent.verticalCenter
                }
            }

            // Compact '+' New Tab Button
            Rectangle {
                id: newTabBtn
                width: 24
                height: 24
                radius: 6
                color: newTabHover.containsMouse ? root.pal.hoverFill : "transparent"
                Accessible.role: Accessible.Button
                Accessible.name: "New tab"
                anchors {
                    right: windowControls.left
                    rightMargin: 10
                    verticalCenter: parent.verticalCenter
                }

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

            WindowControls {
                id: windowControls
                targetWindow: root
                isDark: root.isDark
                accentIndex: root.activeBridge ? root.activeBridge.accentIndex : 0
                z: 5
                anchors {
                    right: parent.right
                    rightMargin: 12
                    verticalCenter: parent.verticalCenter
                }
            }

            Rectangle {
                height: 1
                color: root.pal.borderHairline
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
            }
        }

        // Compact Tab Strip (shown only when 2+ tabs exist)
        Rectangle {
            id: tabStrip
            width: parent.width
            height: root.tabs.length > 1 ? 30 : 0
            visible: root.tabs.length > 1
            color: root.pal.bgSidebar
            clip: true
            anchors.top: headerBar.bottom

            Row {
                spacing: 4
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    leftMargin: 8
                    rightMargin: 8
                }

                Repeater {
                    model: tabsModel
                    delegate: Rectangle {
                        id: tabPill
                        required property int tabIdx
                        required property string tabTitle
                        required property bool running
                        readonly property bool isSel: tabPill.tabIdx === root.activeTabIndex
                        width: Math.max(96, Math.min(220, (tabStrip.width - 24) / Math.max(1, root.tabs.length) - 4))
                        height: 22
                        radius: 6
                        color: tabPill.isSel ? root.pal.bgCanvas : (tabMouse.containsMouse ? root.pal.hoverFill : "transparent")
                        border.color: tabPill.isSel ? root.pal.borderHairline : "transparent"
                        border.width: tabPill.isSel ? 1 : 0

                        Text {
                            text: tabPill.tabTitle
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: tabPill.isSel ? root.pal.textPrimary : root.pal.textSecondary
                            font { family: "Inter"; pixelSize: 11; weight: tabPill.isSel ? Font.Medium : Font.Normal }
                            anchors {
                                left: parent.left
                                leftMargin: 8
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
                            width: 16
                            height: 16
                            radius: 8
                            color: closeTabMouse.containsMouse ? root.pal.hoverFill : "transparent"
                            z: 2
                            anchors {
                                right: parent.right
                                rightMargin: 3
                                verticalCenter: parent.verticalCenter
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "×"
                                color: root.pal.textSecondary
                                font { family: "Inter"; pixelSize: 12 }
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

            Rectangle {
                height: 1
                color: root.pal.borderHairline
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
                top: tabStrip.bottom
                bottom: parent.bottom
                left: parent.left
                right: parent.right
                margins: 2
            }

            Item {
                id: tabHost
                anchors.fill: parent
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
                width: 310
                height: 36
                radius: 10
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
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
                        leftMargin: 10
                        rightMargin: 8
                    }

                    TextInput {
                        id: searchInput
                        width: 142
                        color: root.pal.textPrimary
                        selectionColor: root.acc.primary
                        clip: true
                        font { family: "Inter"; pixelSize: 12 }
                        anchors.verticalCenter: parent.verticalCenter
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

                    Text {
                        width: 44
                        horizontalAlignment: Text.AlignRight
                        text: (root.activeBridge && root.activeBridge.searchMatchCount > 0)
                              ? ((root.activeBridge.searchCurrentIndex + 1) + "/" + root.activeBridge.searchMatchCount)
                              : "0/0"
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 11 }
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Rectangle {
                        width: 22
                        height: 22
                        radius: 5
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
                        width: 20
                        height: 22
                        radius: 5
                        color: prevMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.centerIn: parent; text: "↑"; color: root.pal.textPrimary; font { pixelSize: 12 } }
                        MouseArea {
                            id: prevMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.activeBridge) root.activeBridge.prevSearchMatch()
                        }
                    }

                    Rectangle {
                        width: 20
                        height: 22
                        radius: 5
                        color: nextMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter
                        Text { anchors.centerIn: parent; text: "↓"; color: root.pal.textPrimary; font { pixelSize: 12 } }
                        MouseArea {
                            id: nextMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.activeBridge) root.activeBridge.nextSearchMatch()
                        }
                    }

                    Rectangle {
                        width: 20
                        height: 22
                        radius: 5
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

            // Scrollback Track & Draggable Thumb
            Item {
                id: scrollTrack
                readonly property int sbSize: root.activeBridge ? root.activeBridge.scrollbackSize : 0
                readonly property int sbOff: root.activeBridge ? root.activeBridge.scrollOffset : 0
                readonly property int viewRows: root.activeBridge ? root.activeBridge.rows : 24
                readonly property real totalLines: Math.max(1, sbSize + viewRows)
                readonly property real thumbRatio: Math.max(0.08, Math.min(1.0, viewRows / totalLines))
                readonly property real thumbH: Math.max(24, height * thumbRatio)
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
                    width: 4
                    height: scrollTrack.thumbH
                    radius: 2
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: scrollTrack.scrollFrac * scrollTrack.scrollRangePx
                    color: root.isDark ? Qt.rgba(1, 1, 1, 0.34) : Qt.rgba(0, 0, 0, 0.28)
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

            // Scrollback Jump-to-Bottom Pill
            Rectangle {
                width: jumpRow.implicitWidth + 20
                height: 26
                radius: 13
                color: root.pal.bgCard
                border.color: root.pal.borderHairline
                border.width: 1
                visible: root.activeBridge && root.activeBridge.scrollOffset > 0 && !root.shellExited
                z: 18
                Accessible.role: Accessible.Button
                Accessible.name: "Jump to latest output"
                anchors {
                    bottom: parent.bottom
                    bottomMargin: 12
                    horizontalCenter: parent.horizontalCenter
                }

                Row {
                    id: jumpRow
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        text: "Scrolled up " + (root.activeBridge ? root.activeBridge.scrollOffset : 0) + " lines"
                        textFormat: Text.PlainText
                        color: root.pal.textSecondary
                        font { family: "Inter"; pixelSize: 11 }
                    }
                    Text {
                        text: "Bottom"
                        textFormat: Text.PlainText
                        color: root.acc.primary
                        font { family: "Inter"; pixelSize: 11; weight: Font.DemiBold }
                    }
                }

                MouseArea {
                    anchors.fill: parent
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

            // Right-Click Context Menu
            Rectangle {
                id: ctxMenu
                x: root.menuX
                y: root.menuY
                width: 196
                height: ctxCol.implicitHeight + 12
                radius: 10
                color: root.pal.bgCard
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

                        delegate: Rectangle {
                            id: menuRow
                            required property string label
                            required property string shortcut
                            required property string actionId
                            readonly property bool itemEnabled: {
                                if (menuRow.actionId === "copy") return root.activeCanvas ? root.activeCanvas.hasSelection : false;
                                if (menuRow.actionId === "paste") return root.activeBridge ? root.activeBridge.shellRunning : false;
                                if (menuRow.actionId === "zoomReset") return root.activeBridge ? root.activeBridge.fontSize !== 10 : false;
                                return true;
                            }
                            width: ctxCol.width
                            height: 28
                            radius: 6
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
                                font { family: "Inter"; pixelSize: 10 }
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
                                    } else if (menuRow.actionId === "zoomReset" && root.activeBridge) root.activeBridge.zoomReset();
                                    else if (menuRow.actionId === "newTab") root.createTab(root.activeBridge ? root.activeBridge.currentDir : "");
                                    else if (menuRow.actionId === "newWin" && root.activeBridge) root.activeBridge.openNewWindow();
                                }
                            }
                        }
                    }
                }
            }

            // Inline Process Exited Banner with Restart / Close Actions
            Rectangle {
                id: exitBanner
                width: exitRow.implicitWidth + 24
                height: 36
                radius: 18
                color: root.pal.bgCard
                border.color: Qt.rgba(root.pal.error.r, root.pal.error.g, root.pal.error.b, 0.50)
                border.width: 1
                opacity: root.shellExited ? 1.0 : 0.0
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
                              ? qsTr("Session exited (code %1)").arg(root.activeBridge.exitCode)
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
    }
}
