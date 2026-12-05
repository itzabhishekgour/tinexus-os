// ============================================================================
// FilesToolbar.qml — Top Window Bar, Navigation, View Mode, Breadcrumb & Search
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Rectangle {
    id: toolbarRoot
    required property var appWin

    property alias addressInput: addressInput
    property alias searchInput: searchInput
    property alias searchDebounceTimer: searchDebounceTimer

    Layout.fillWidth: true
    height: 52
    color: appWin.toolbarBg
    border.color: appWin.borderSubtle
    border.width: 1
    z: 20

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
    }

    MouseArea {
        anchors.fill: parent
        z: -1
        onPressed: appWin.startSystemMove()
        onDoubleClicked: {
            if (appWin.visibility === Window.Maximized) {
                appWin.showNormal();
            } else {
                appWin.showMaximized();
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 8

        // Navigation: Back / Forward / Up
        Row {
            spacing: 4
            Layout.alignment: Qt.AlignVCenter

            Rectangle {
                width: 28; height: 28; radius: 7
                color: (typeof bridge !== "undefined" && bridge.canGoBack) ? (bMouse.pressed ? appWin.pressBg : (bMouse.containsMouse ? appWin.hoverBg : "transparent")) : "transparent"
                opacity: (typeof bridge !== "undefined" && bridge.canGoBack) ? 1.0 : 0.35
                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "chevron-left"
                    size: 13
                    color: (typeof bridge !== "undefined" && bridge.canGoBack) ? appWin.textPrimary : appWin.textMuted
                }
                MouseArea {
                    id: bMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    enabled: typeof bridge !== "undefined" && bridge.canGoBack
                    onClicked: bridge.goBack()
                }
            }

            Rectangle {
                width: 28; height: 28; radius: 7
                color: (typeof bridge !== "undefined" && bridge.canGoForward) ? (fMouse.pressed ? appWin.pressBg : (fMouse.containsMouse ? appWin.hoverBg : "transparent")) : "transparent"
                opacity: (typeof bridge !== "undefined" && bridge.canGoForward) ? 1.0 : 0.35
                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "chevron-right"
                    size: 13
                    color: (typeof bridge !== "undefined" && bridge.canGoForward) ? appWin.textPrimary : appWin.textMuted
                }
                MouseArea {
                    id: fMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    enabled: typeof bridge !== "undefined" && bridge.canGoForward
                    onClicked: bridge.goForward()
                }
            }

            Rectangle {
                width: 28; height: 28; radius: 7
                color: uMouse.pressed ? appWin.pressBg : (uMouse.containsMouse ? appWin.hoverBg : "transparent")
                TinexusVectorIcon {
                    anchors.centerIn: parent
                    name: "arrow-up"
                    size: 13
                    color: appWin.textPrimary
                }
                MouseArea {
                    id: uMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { if (typeof bridge !== "undefined") bridge.goUp() }
                }
            }
        }

        // 4-Segment View Mode Switcher [ Icons | List | Columns | Gallery ]
        Rectangle {
            height: 28
            width: 144
            radius: 7
            color: appWin.inputBg
            border.color: appWin.borderSubtle
            border.width: 1
            Layout.alignment: Qt.AlignVCenter

            Row {
                anchors.fill: parent

                Repeater {
                    model: [
                        { iconName: "view-icons", mode: 0, tip: "Icons" },
                        { iconName: "view-list", mode: 1, tip: "List" },
                        { iconName: "view-columns", mode: 2, tip: "Columns" },
                        { iconName: "view-gallery", mode: 3, tip: "Gallery" }
                    ]

                    delegate: Rectangle {
                        width: 36
                        height: 28
                        radius: 6
                        readonly property bool isActive: typeof bridge !== "undefined" && bridge.currentViewMode === modelData.mode
                        color: isActive ? appWin.accentColor : (segMouse.pressed ? appWin.pressBg : (segMouse.containsMouse ? appWin.hoverBg : "transparent"))
                        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                        TinexusVectorIcon {
                            anchors.centerIn: parent
                            name: modelData.iconName
                            size: 14
                            color: isActive ? appWin.accentBtnText : appWin.textSecondary
                        }

                        MouseArea {
                            id: segMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.currentViewMode = modelData.mode;
                                }
                            }
                        }
                    }
                }
            }
        }

        // New Folder Button (+) — clean borderless toolbar pill
        Rectangle {
            width: 28
            height: 28
            radius: 7
            color: newFMouse.pressed ? appWin.pressBg : (newFMouse.containsMouse ? appWin.hoverBg : "transparent")
            Layout.alignment: Qt.AlignVCenter
            ToolTip.visible: newFMouse.containsMouse
            ToolTip.text: "New Folder (Ctrl+Shift+N)"
            ToolTip.delay: 400

            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "plus"
                size: 13
                color: appWin.textPrimary
            }

            MouseArea {
                id: newFMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: appWin.newFolderDialogVisible = true
            }
        }

        // Hidden Files Toggle Button (Ctrl+H)
        Rectangle {
            width: 28
            height: 28
            radius: 7
            readonly property bool activeHidden: typeof bridge !== "undefined" && bridge.showHiddenFiles
            color: activeHidden ? Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.22)
                                : (hidMouse.pressed ? appWin.pressBg : (hidMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            ToolTip.visible: hidMouse.containsMouse
            ToolTip.text: "Toggle Hidden Files (Ctrl+H)"
            ToolTip.delay: 400

            TinexusVectorIcon {
                anchors.centerIn: parent
                name: "eye"
                size: 14
                color: parent.activeHidden ? appWin.accentColor : appWin.textPrimary
            }

            MouseArea {
                id: hidMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") bridge.toggleHiddenFiles();
                }
            }
        }

        // Preview Inspector Toggle Button (Ctrl+I)
        Rectangle {
            width: 28
            height: 28
            radius: 7
            readonly property bool activePreview: typeof bridge !== "undefined" && bridge.previewVisible
            color: activePreview ? Qt.rgba(appWin.accentColor.r, appWin.accentColor.g, appWin.accentColor.b, 0.22)
                                 : (prevToggleMouse.pressed ? appWin.pressBg : (prevToggleMouse.containsMouse ? appWin.hoverBg : "transparent"))
            Layout.alignment: Qt.AlignVCenter
            ToolTip.visible: prevToggleMouse.containsMouse
            ToolTip.text: "Show Preview Inspector (Ctrl+I)"
            ToolTip.delay: 400

            Row {
                anchors.centerIn: parent
                spacing: 2
                Rectangle {
                    width: 7; height: 11; radius: 1.5
                    color: "transparent"
                    border.width: 1.3
                    border.color: (typeof bridge !== "undefined" && bridge.previewVisible) ? appWin.accentColor : appWin.textPrimary
                }
                Rectangle {
                    width: 4; height: 11; radius: 1
                    color: (typeof bridge !== "undefined" && bridge.previewVisible) ? appWin.accentColor : appWin.textSecondary
                }
            }

            MouseArea {
                id: prevToggleMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") bridge.togglePreview();
                }
            }
        }

        // Path Breadcrumb & Editable Address Bar (Ctrl+L)
        Rectangle {
            id: addressBarContainer
            Layout.fillWidth: true
            Layout.minimumWidth: 110
            height: 28
            radius: 6
            clip: true
            color: appWin.inputBg
            border.color: (typeof bridge !== "undefined" && bridge.addressError !== "")
                          ? appWin.pal.error
                          : (appWin.addressBarEditMode ? appWin.acc.focus_ring : appWin.borderSubtle)
            border.width: (appWin.addressBarEditMode || (typeof bridge !== "undefined" && bridge.addressError !== "")) ? 2 : 1
            Layout.alignment: Qt.AlignVCenter

            // Interactive Clickable Breadcrumb Display Mode
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6
                visible: !appWin.addressBarEditMode

                FileVectorIcon {
                    iconKind: "folder"
                    iconName: (typeof bridge !== "undefined" && bridge.isInTrash) ? "user-trash" : "inode-directory"
                    isDir: true
                    iconSize: 16
                    Layout.alignment: Qt.AlignVCenter
                }

                Item {
                    id: pathFieldWrapper
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    MouseArea {
                        id: emptyPathClickMouse
                        anchors.fill: parent
                        z: 0
                        cursorShape: Qt.IBeamCursor
                        onClicked: {
                            appWin.addressBarEditMode = true;
                            addressInput.text = typeof bridge !== "undefined" ? bridge.currentPath : "/";
                            addressInput.forceActiveFocus();
                            addressInput.selectAll();
                        }
                    }

                    Flickable {
                        id: crumbFlick
                        z: 1
                        width: Math.min(crumbRow.implicitWidth, parent.width)
                        height: parent.height
                        clip: true
                        interactive: contentWidth > width
                        contentWidth: crumbRow.implicitWidth
                        contentHeight: height
                        boundsBehavior: Flickable.StopAtBounds
                        onContentWidthChanged: {
                            if (contentWidth > width) {
                                contentX = contentWidth - width
                            }
                        }

                        Row {
                            id: crumbRow
                            height: parent.height
                            spacing: 2

                            Repeater {
                                model: typeof bridge !== "undefined" ? bridge.breadcrumbs : []

                                delegate: Row {
                                    height: parent.height
                                    spacing: 2

                                    Text {
                                        visible: index > 0
                                        text: "›"
                                        color: appWin.textMuted
                                        font.pixelSize: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                    }

                                    Rectangle {
                                        id: crumbItemRect
                                        readonly property bool isLast: index === (typeof bridge !== "undefined" ? bridge.breadcrumbs.length - 1 : 0)
                                        width: crumbLbl.implicitWidth + 10
                                        height: 22
                                        radius: 5
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: crumbMouse.containsMouse ? appWin.hoverBg : "transparent"

                                        Text {
                                            id: crumbLbl
                                            anchors.centerIn: parent
                                            text: modelData.label || ""
                                            color: crumbItemRect.isLast ? appWin.textPrimary : appWin.textSecondary
                                            font.pixelSize: 12
                                            font.weight: crumbItemRect.isLast ? Font.DemiBold : Font.Normal
                                        }

                                        MouseArea {
                                            id: crumbMouse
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
                    }
                }

                Item {
                    width: 16
                    height: 16
                    Layout.alignment: Qt.AlignVCenter
                    TinexusVectorIcon {
                        anchors.centerIn: parent
                        name: "refresh"
                        size: 13
                        color: refMouse.containsMouse ? appWin.accentColor : appWin.textSecondary
                    }
                    MouseArea {
                        id: refMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: { if (typeof bridge !== "undefined") bridge.refresh() }
                    }
                }
            }

            // Editable Address Input Mode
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

        // Toolbar Search Bar (Ctrl+F)
        Rectangle {
            id: searchBarBox
            width: searchInput.activeFocus || (searchInput.text.length > 0) ? 175 : 130
            height: 28
            radius: 6
            clip: true
            color: appWin.inputBg
            border.color: searchInput.activeFocus ? appWin.acc.focus_ring : appWin.borderSubtle
            border.width: searchInput.activeFocus ? 2 : 1
            Layout.alignment: Qt.AlignVCenter

            Behavior on width {
                NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
            }

            MouseArea {
                anchors.fill: parent
                z: -1
                cursorShape: Qt.IBeamCursor
                onClicked: searchInput.forceActiveFocus()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6

                TinexusVectorIcon {
                    name: "search"
                    size: 12
                    color: appWin.textMuted
                    Layout.alignment: Qt.AlignVCenter
                }

                TextInput {
                    id: searchInput
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: appWin.textPrimary
                    font.pixelSize: 12
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    selectByMouse: true

                    Text {
                        text: typeof bridge !== "undefined" ? ("Search " + bridge.currentDirName) : "Search"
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

                    Keys.onEscapePressed: {
                        searchDebounceTimer.stop();
                        searchInput.text = "";
                        searchInput.focus = false;
                        if (typeof bridge !== "undefined") {
                            bridge.clearSearch();
                        }
                    }
                }

                Rectangle {
                    width: 16
                    height: 16
                    radius: 8
                    color: "transparent"
                    visible: searchInput.text.length > 0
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
                            if (typeof bridge !== "undefined") {
                                bridge.clearSearch();
                            }
                        }
                    }
                }
            }
        }

        // Top-Right Signature Geometric Window Controls
        WindowControls {
            targetWindow: appWin
            isDark: appWin.isDark
            accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
            Layout.alignment: Qt.AlignVCenter
        }
    }
}
