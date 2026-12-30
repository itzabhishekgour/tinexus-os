// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesToolbar.qml — Responsive Single-Row Toolbar, Collapsible Breadcrumb & Search
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: toolbarRoot
    required property var appWin

    property alias addressBarContainer: addressBarContainer
    property alias addressInput: addressInput
    property alias searchBarBox: searchBarBox
    property alias searchInput: searchInput
    property alias searchDebounceTimer: searchDebounceTimer
    property bool compactSearchOpen: false

    readonly property bool compactSearchMode: toolbarRoot.width < 760
    readonly property bool showExpandedSearch: !compactSearchMode || compactSearchOpen

    Layout.fillWidth: true
    Layout.preferredHeight: 50
    height: 50
    color: appWin.toolbarBg
    z: 20

    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: appWin.borderSubtle
    }

    Timer {
        id: searchDebounceTimer
        interval: 160
        repeat: false
        onTriggered: {
            if (typeof bridge !== "undefined") {
                if (searchInput.text.trim() === "") {
                    bridge.clearSearch();
                } else {
                    bridge.startSearch(searchInput.text, true);
                }
            }
        }
    }

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onSearchQueryChanged() {
            if (typeof bridge !== "undefined" && searchInput.text !== bridge.searchQuery) {
                searchInput.text = bridge.searchQuery;
            }
        }
        function onCurrentPathChanged() {
            searchDebounceTimer.stop();
            if (typeof bridge !== "undefined" && !bridge.isSearching && searchInput.text !== bridge.searchQuery) {
                searchInput.text = bridge.searchQuery;
            }
        }
    }

    onCompactSearchModeChanged: {
        if (!compactSearchMode) compactSearchOpen = false;
    }

    MouseArea {
        anchors.fill: parent
        z: -1
        onPressed: {
            appWin.closeAllToolbarPopups();
            appWin.startSystemMove();
        }
        onDoubleClicked: {
            if (appWin.visibility === Window.Maximized) {
                appWin.showNormal();
            } else {
                appWin.showMaximized();
            }
        }
    }

    RowLayout {
        id: tbRow
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 6

        // ── Sidebar Toggle Button (Ctrl+B) ──────────────────────────────────
        Rectangle {
            id: sidebarToggleBtn
            objectName: "sidebarToggleBtn"
            width: 28
            height: 28
            radius: 7
            readonly property bool sidebarOpen: typeof bridge === "undefined" || !bridge.sidebarCollapsed
            color: sidebarOpen
                   ? appWin.selectedBg
                   : (sbToggleMouse.pressed ? appWin.pressBg : (sbToggleMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            TinexusToolTip {
                objectName: "sidebarToggleToolTip"
                darkMode: appWin.isDark
                visible: sbToggleMouse.containsMouse
                text: "Toggle Sidebar (Ctrl+B)"
                delay: 400
            }
            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "inspector"
                size: 14
                color: parent.sidebarOpen ? appWin.accentColor : appWin.textPrimary
                transform: Scale { origin.x: 7; xScale: -1 }
            }
            MouseArea {
                id: sbToggleMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    appWin.closeAllToolbarPopups();
                    if (typeof bridge !== "undefined") bridge.toggleSidebar();
                }
            }
        }

        // ── Navigation: Back / Forward ───────────────────────────────────────
        Row {
            spacing: 2
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                width: 26; height: 26; radius: 6
                color: (typeof bridge !== "undefined" && bridge.canGoBack)
                       ? (bMouse.pressed ? appWin.pressBg : (bMouse.containsMouse ? appWin.hoverBg : "transparent"))
                       : "transparent"
                opacity: (typeof bridge !== "undefined" && bridge.canGoBack) ? 1.0 : 0.35
                TinexusToolTip {
                    darkMode: appWin.isDark
                    visible: bMouse.containsMouse && bMouse.enabled
                    text: "Back (Alt+Left)"
                    delay: 400
                }
                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "back"
                    size: 14
                    color: (typeof bridge !== "undefined" && bridge.canGoBack) ? appWin.textPrimary : appWin.textMuted
                }
                MouseArea {
                    id: bMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    enabled: typeof bridge !== "undefined" && bridge.canGoBack
                    onClicked: { appWin.closeAllToolbarPopups(); bridge.goBack(); }
                }
            }

            Rectangle {
                width: 26; height: 26; radius: 6
                color: (typeof bridge !== "undefined" && bridge.canGoForward)
                       ? (fMouse.pressed ? appWin.pressBg : (fMouse.containsMouse ? appWin.hoverBg : "transparent"))
                       : "transparent"
                opacity: (typeof bridge !== "undefined" && bridge.canGoForward) ? 1.0 : 0.35
                TinexusToolTip {
                    darkMode: appWin.isDark
                    visible: fMouse.containsMouse && fMouse.enabled
                    text: "Forward (Alt+Right)"
                    delay: 400
                }
                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "forward"
                    size: 14
                    color: (typeof bridge !== "undefined" && bridge.canGoForward) ? appWin.textPrimary : appWin.textMuted
                }
                MouseArea {
                    id: fMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    enabled: typeof bridge !== "undefined" && bridge.canGoForward
                    onClicked: { appWin.closeAllToolbarPopups(); bridge.goForward(); }
                }
            }
        }

        // ── Collapsible Breadcrumb & Editable Address Bar (Ctrl+L) ──────────
        Rectangle {
            id: addressBarContainer
            Layout.fillWidth: true
            Layout.minimumWidth: 80
            Layout.preferredHeight: 28
            radius: 7
            clip: true
            color: appWin.addressBarEditMode ? appWin.inputBg : "transparent"
            border.color: (typeof bridge !== "undefined" && bridge.addressError !== "")
                          ? appWin.errorColor
                          : (appWin.addressBarEditMode ? appWin.acc.focus_ring : "transparent")
            border.width: (appWin.addressBarEditMode || (typeof bridge !== "undefined" && bridge.addressError !== "")) ? 1.5 : 0
            Layout.alignment: Qt.AlignVCenter

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 4
                spacing: 4
                visible: !appWin.addressBarEditMode

                Item {
                    id: pathFieldWrapper
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    // Compute collapsed breadcrumb display model whenever breadcrumbs or width change
                    readonly property var rawCrumbs: typeof bridge !== "undefined" ? bridge.breadcrumbs : []
                    readonly property var displayModel: {
                        var list = rawCrumbs;
                        if (!list || list.length === 0) return [];
                        var avail = Math.max(80, pathFieldWrapper.width - 8);
                        // Estimate width roughly (~7px per char + 24px per pill/chevron)
                        var estTotal = 0;
                        for (var i = 0; i < list.length; ++i) {
                            estTotal += String(list[i].label || "").length * 7.2 + 24;
                        }
                        if (list.length <= 2 || estTotal <= avail) {
                            var flat = [];
                            for (var j = 0; j < list.length; ++j) {
                                flat.push({
                                    isEllipsis: false,
                                    label: list[j].label || "",
                                    path: list[j].path || "",
                                    isLast: j === list.length - 1,
                                    hiddenItems: []
                                });
                            }
                            return flat;
                        }
                        // Keep first + ellipsis + trailing segments that fit cleanly
                        var trailing = [];
                        var firstEst = String(list[0].label || "").length * 7.2 + 24;
                        var ellEst = 36;
                        var budget = avail - firstEst - ellEst;
                        for (var k = list.length - 1; k >= 1; --k) {
                            var segEst = String(list[k].label || "").length * 7.2 + 24;
                            if (trailing.length === 0 || budget >= segEst) {
                                trailing.unshift(list[k]);
                                budget -= segEst;
                            } else {
                                break;
                            }
                        }
                        var collapsedCount = list.length - 1 - trailing.length;
                        if (collapsedCount <= 0) {
                            var allOut = [];
                            for (var a = 0; a < list.length; ++a) {
                                allOut.push({
                                    isEllipsis: false,
                                    label: list[a].label || "",
                                    path: list[a].path || "",
                                    isLast: a === list.length - 1,
                                    hiddenItems: []
                                });
                            }
                            return allOut;
                        }
                        var hidden = list.slice(1, 1 + collapsedCount);
                        var res = [{
                            isEllipsis: false,
                            label: list[0].label || "",
                            path: list[0].path || "",
                            isLast: false,
                            hiddenItems: []
                        }, {
                            isEllipsis: true,
                            label: "...",
                            path: "",
                            isLast: false,
                            hiddenItems: hidden
                        }];
                        for (var t = 0; t < trailing.length; ++t) {
                            res.push({
                                isEllipsis: false,
                                label: trailing[t].label || "",
                                path: trailing[t].path || "",
                                isLast: t === trailing.length - 1,
                                hiddenItems: []
                            });
                        }
                        return res;
                    }

                    MouseArea {
                        id: emptyPathClickMouse
                        anchors.fill: parent
                        z: 0
                        acceptedButtons: Qt.LeftButton
                        preventStealing: true
                        cursorShape: Qt.ArrowCursor
                        property real pressX: 0
                        property real pressY: 0
                        property bool dragStarted: false
                        onPressed: function(mouse) {
                            pressX = mouse.x;
                            pressY = mouse.y;
                            dragStarted = false;
                        }
                        onPositionChanged: function(mouse) {
                            if (!dragStarted && (pressedButtons & Qt.LeftButton)) {
                                if (Math.hypot(mouse.x - pressX, mouse.y - pressY) >= 5) {
                                    dragStarted = true;
                                    appWin.closeAllToolbarPopups();
                                    appWin.startSystemMove();
                                }
                            }
                        }
                        onClicked: {
                            if (!dragStarted) {
                                appWin.closeAllToolbarPopups();
                                appWin.addressBarEditMode = true;
                                addressInput.text = typeof bridge !== "undefined" ? bridge.currentPath : "/";
                                addressInput.forceActiveFocus();
                                addressInput.selectAll();
                            }
                        }
                        onDoubleClicked: {
                            if (!dragStarted) {
                                if (appWin.visibility === Window.Maximized) {
                                    appWin.showNormal();
                                } else {
                                    appWin.showMaximized();
                                }
                            }
                        }
                    }

                    Row {
                        id: crumbRow
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        spacing: 2
                        z: 1

                        Repeater {
                            model: pathFieldWrapper.displayModel

                            delegate: Row {
                                height: 24
                                spacing: 2

                                TinexusVectorIcon {
                                    visible: index > 0
                                    name: "chevron-right-small"
                                    size: 11
                                    color: appWin.textMuted
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Rectangle {
                                    id: crumbBtn
                                    readonly property real maxSegWidth: modelData.isLast
                                                                        ? Math.max(60, pathFieldWrapper.width * 0.55)
                                                                        : Math.max(44, pathFieldWrapper.width * 0.30)
                                    width: modelData.isEllipsis
                                           ? 24
                                           : Math.min(maxSegWidth, crumbLbl.implicitWidth + 10)
                                    height: 22
                                    radius: 5
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: crumbDropTarget.activeDragHover
                                           ? (crumbDropTarget.dropAllowed ? appWin.selectedBg : Qt.rgba(appWin.errorColor.r, appWin.errorColor.g, appWin.errorColor.b, 0.16))
                                           : (crumbMouse.containsMouse ? appWin.hoverBg : "transparent")
                                    border.color: crumbDropTarget.activeDragHover
                                                  ? (crumbDropTarget.dropAllowed ? appWin.accentColor : appWin.errorColor)
                                                  : "transparent"
                                    border.width: crumbDropTarget.activeDragHover ? 1.5 : 0

                                    FolderDropTarget {
                                        id: crumbDropTarget
                                        anchors.fill: parent
                                        z: 2
                                        enabled: !modelData.isEllipsis && Boolean(modelData.path && modelData.path.length > 0)
                                        appWin: toolbarRoot.appWin
                                        targetPath: modelData.path || ""
                                        enableSpringLoad: !modelData.isLast && !modelData.isEllipsis
                                        useSpringOpenItem: false
                                    }

                                    Text {
                                        id: crumbLbl
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.leftMargin: 5
                                        anchors.rightMargin: 5
                                        horizontalAlignment: Text.AlignHCenter
                                        text: modelData.label
                                        color: modelData.isLast ? appWin.textPrimary : appWin.textSecondary
                                        font.pixelSize: 12
                                        font.weight: modelData.isLast ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideMiddle
                                    }

                                    MouseArea {
                                        id: crumbMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (modelData.isEllipsis) {
                                                var pt = crumbBtn.mapToItem(appWin.contentItem, 0, crumbBtn.height + 6);
                                                appWin.closeAllToolbarPopups();
                                                appWin.breadcrumbHiddenItems = modelData.hiddenItems;
                                                appWin.breadcrumbPopupX = pt.x;
                                                appWin.breadcrumbPopupY = pt.y;
                                                appWin.breadcrumbPopupVisible = true;
                                            } else {
                                                appWin.closeAllToolbarPopups();
                                                if (typeof bridge !== "undefined" && modelData.path) {
                                                    bridge.cd(modelData.path);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Editable Address Input Mode (Ctrl+L)
            TextInput {
                id: addressInput
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                visible: appWin.addressBarEditMode
                clip: true
                color: appWin.textPrimary
                font.pixelSize: 12
                verticalAlignment: TextInput.AlignVCenter
                selectByMouse: true

                onVisibleChanged: {
                    if (visible) {
                        forceActiveFocus();
                        selectAll();
                    }
                }

                onActiveFocusChanged: {
                    if (!activeFocus && appWin.addressBarEditMode) {
                        appWin.addressBarEditMode = false;
                        if (typeof bridge !== "undefined") bridge.clearAddressError();
                    }
                }

                onTextChanged: {
                    if (typeof bridge !== "undefined" && bridge.addressError !== "") {
                        bridge.clearAddressError();
                    }
                }

                Keys.onReturnPressed: commitAddress()
                Keys.onEnterPressed: commitAddress()
                Keys.onEscapePressed: {
                    appWin.addressBarEditMode = false;
                    if (typeof bridge !== "undefined") bridge.clearAddressError();
                }

                function commitAddress() {
                    if (typeof bridge !== "undefined") {
                        var ok = bridge.navigateToPath(text);
                        if (ok) {
                            appWin.addressBarEditMode = false;
                        }
                    }
                }
            }
        }

        // ── 4-Segment View Mode Switcher [ Grid | List | Columns | Gallery ] ──
        Rectangle {
            height: 28
            Layout.preferredWidth: 114
            radius: 7
            color: appWin.inputBg
            border.color: appWin.borderSubtle
            border.width: 1
            Layout.alignment: Qt.AlignVCenter

            Row {
                anchors.fill: parent
                anchors.margins: 1
                spacing: 0

                Repeater {
                    model: [
                        { iconName: "view-grid", mode: 0, tip: "Grid View (Ctrl+1)" },
                        { iconName: "view-list", mode: 1, tip: "List View (Ctrl+2)" },
                        { iconName: "view-columns", mode: 2, tip: "Column View (Ctrl+3)" },
                        { iconName: "view-gallery", mode: 3, tip: "Gallery View (Ctrl+4)" }
                    ]

                    delegate: Rectangle {
                        width: 28
                        height: 26
                        radius: 6
                        readonly property bool isActive: typeof bridge !== "undefined" && bridge.currentViewMode === modelData.mode
                        color: isActive ? appWin.selectedBg
                                        : (segMouse.pressed ? appWin.pressBg : (segMouse.containsMouse ? appWin.hoverBg : "transparent"))
                        Behavior on color { ColorAnimation { duration: 110; easing.type: Easing.OutCubic } }

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: modelData.iconName
                            size: 14
                            color: isActive ? appWin.accentColor : appWin.textSecondary
                        }

                        TinexusToolTip {
                            darkMode: appWin.isDark
                            visible: segMouse.containsMouse
                            text: modelData.tip
                            delay: 400
                        }

                        MouseArea {
                            id: segMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                appWin.closeAllToolbarPopups();
                                if (typeof bridge !== "undefined") {
                                    bridge.currentViewMode = modelData.mode;
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Sort Dropdown Button ────────────────────────────────────────────
        Rectangle {
            id: sortBtn
            width: 28
            height: 28
            radius: 7
            color: appWin.toolbarSortMenuVisible
                   ? appWin.selectedBg
                   : (sortMouse.pressed ? appWin.pressBg : (sortMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            TinexusToolTip {
                darkMode: appWin.isDark
                visible: sortMouse.containsMouse
                text: "Sort By"
                delay: 400
            }

            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "sort"
                size: 14
                color: appWin.toolbarSortMenuVisible ? appWin.accentColor : appWin.textPrimary
            }

            MouseArea {
                id: sortMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    var wasOpen = appWin.toolbarSortMenuVisible;
                    appWin.closeAllToolbarPopups();
                    if (!wasOpen) {
                        var pt = sortBtn.mapToItem(appWin.contentItem, 0, sortBtn.height + 6);
                        appWin.toolbarSortMenuX = pt.x;
                        appWin.toolbarSortMenuY = pt.y;
                        appWin.toolbarSortMenuVisible = true;
                    }
                }
            }
        }

        // ── Preview Inspector Toggle (kept single clean button) ────────────
        Rectangle {
            id: inspectorBtn
            width: 28; height: 28; radius: 7
            readonly property bool activePreview: typeof bridge !== "undefined" && bridge.previewVisible
            color: activePreview ? appWin.selectedBg
                                 : (prevToggleMouse.pressed ? appWin.pressBg : (prevToggleMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            TinexusToolTip {
                objectName: "inspectorToggleToolTip"
                darkMode: appWin.isDark
                visible: prevToggleMouse.containsMouse
                text: "Toggle Preview Inspector (Ctrl+I)"
                delay: 400
            }
            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "inspector"
                size: 14
                color: parent.activePreview ? appWin.accentColor : appWin.textPrimary
            }
            MouseArea {
                id: prevToggleMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { appWin.closeAllToolbarPopups(); if (typeof bridge !== "undefined") bridge.togglePreview(); }
            }
        }

        // ── More Actions Dropdown (New Folder, Hidden, Up, New Tab, Refresh) ──
        Rectangle {
            id: moreBtn
            width: 28; height: 28; radius: 7
            color: appWin.toolbarOverflowVisible
                   ? appWin.selectedBg
                   : (moreMouse.pressed ? appWin.pressBg : (moreMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            TinexusToolTip {
                darkMode: appWin.isDark
                visible: moreMouse.containsMouse
                text: "More Actions"
                delay: 400
            }

            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "more"
                size: 14
                color: appWin.toolbarOverflowVisible ? appWin.accentColor : appWin.textPrimary
            }

            MouseArea {
                id: moreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    var wasOpen = appWin.toolbarOverflowVisible;
                    appWin.closeAllToolbarPopups();
                    if (!wasOpen) {
                        var pt = moreBtn.mapToItem(appWin.contentItem, 0, moreBtn.height + 6);
                        appWin.toolbarOverflowX = pt.x;
                        appWin.toolbarOverflowY = pt.y;
                        appWin.toolbarOverflowVisible = true;
                    }
                }
            }
        }

        // ── Compact Search Icon Button (when narrow < 760px & collapsed) ────
        Rectangle {
            id: searchIconBtn
            visible: !toolbarRoot.showExpandedSearch
            width: 28; height: 28; radius: 7
            color: (searchInput.text.length > 0)
                   ? appWin.selectedBg
                   : (sBtnMouse.pressed ? appWin.pressBg : (sBtnMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            TinexusToolTip {
                darkMode: appWin.isDark
                visible: sBtnMouse.containsMouse
                text: "Search (Ctrl+F)"
                delay: 400
            }

            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "search"
                size: 14
                color: searchInput.text.length > 0 ? appWin.accentColor : appWin.textPrimary
            }

            MouseArea {
                id: sBtnMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: {
                    appWin.closeAllToolbarPopups();
                    toolbarRoot.compactSearchOpen = true;
                    searchInput.forceActiveFocus();
                }
            }
        }

        // ── Search Bar Box (bounded Layout.preferredWidth; never overlaps WindowControls) ──
        Rectangle {
            id: searchBarBox
            objectName: "toolbarSearchBarBox"
            visible: toolbarRoot.showExpandedSearch
            readonly property real targetW: toolbarRoot.compactSearchMode
                                            ? Math.min(180, Math.max(120, toolbarRoot.width - 360))
                                            : ((searchInput.activeFocus || searchInput.text.length > 0)
                                               ? Math.min(180, Math.max(130, Math.round(toolbarRoot.width * 0.21)))
                                               : Math.min(148, Math.max(118, Math.round(toolbarRoot.width * 0.17))))
            Layout.preferredWidth: visible ? targetW : 0
            Layout.maximumWidth: 200
            height: 28
            radius: 7
            clip: true
            color: appWin.inputBg
            border.color: searchInput.activeFocus ? appWin.acc.focus_ring : appWin.borderSubtle
            border.width: searchInput.activeFocus ? 1.5 : 1
            Layout.alignment: Qt.AlignVCenter

            MouseArea {
                anchors.fill: parent
                z: -1
                cursorShape: Qt.IBeamCursor
                onClicked: searchInput.forceActiveFocus()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 6
                spacing: 5

                TinexusVectorIcon {
                    name: "search"
                    size: 12
                    color: appWin.textMuted
                    Layout.alignment: Qt.AlignVCenter
                }

                TextInput {
                    id: searchInput
                    objectName: "toolbarSearchInput"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: appWin.textPrimary
                    font.pixelSize: 12
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    selectByMouse: true

                    Text {
                        text: typeof bridge !== "undefined"
                              ? (bridge.isThisComputer ? "Search Home" : ("Search " + bridge.currentDirName))
                              : "Search"
                        color: appWin.textMuted
                        font.pixelSize: 12
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        visible: !searchInput.text && !searchInput.activeFocus
                    }

                    onTextChanged: {
                        if (typeof bridge === "undefined") return;
                        if (text.trim() === "") {
                            searchDebounceTimer.stop();
                            if (bridge.isSearching || bridge.searchQuery !== "") {
                                bridge.clearSearch();
                            }
                        } else if (bridge.searchQuery !== text) {
                            searchDebounceTimer.restart();
                        }
                    }

                    Keys.onReturnPressed: {
                        if (typeof bridge === "undefined") return;
                        searchDebounceTimer.stop();
                        if (text.trim() === "") bridge.clearSearch();
                        else bridge.startSearch(text, true);
                    }
                    Keys.onEnterPressed: {
                        if (typeof bridge === "undefined") return;
                        searchDebounceTimer.stop();
                        if (text.trim() === "") bridge.clearSearch();
                        else bridge.startSearch(text, true);
                    }

                    Keys.onEscapePressed: {
                        searchDebounceTimer.stop();
                        searchInput.text = "";
                        toolbarRoot.compactSearchOpen = false;
                        if (typeof bridge !== "undefined") {
                            bridge.clearSearch();
                        }
                        if (appWin && typeof appWin.focusViewport === "function") {
                            appWin.focusViewport();
                        }
                    }
                }

                Rectangle {
                    width: 16
                    height: 16
                    radius: 8
                    color: clearMouse.containsMouse ? appWin.hoverBg : "transparent"
                    visible: searchInput.text.length > 0 || (toolbarRoot.compactSearchMode && toolbarRoot.compactSearchOpen)
                    Layout.alignment: Qt.AlignVCenter

                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 9
                        color: clearMouse.containsMouse ? appWin.textPrimary : appWin.textMuted
                    }

                    MouseArea {
                        id: clearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            searchDebounceTimer.stop();
                            searchInput.text = "";
                            toolbarRoot.compactSearchOpen = false;
                            if (typeof bridge !== "undefined") {
                                bridge.clearSearch();
                            }
                            if (appWin && typeof appWin.focusViewport === "function") {
                                appWin.focusViewport();
                            }
                        }
                    }
                }
            }
        }

        // ── Top-Right Signature Geometric Window Controls (Protected) ─────────
        WindowControls {
            targetWindow: appWin
            isDark: appWin.isDark
            accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: 76
        }
    }
}
