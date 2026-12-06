// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ApplicationWindow {
    id: rootWindow
    visible: true
    width: 960
    height: 640
    minimumWidth: 620
    minimumHeight: 420
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: (typeof bridge !== "undefined" ? bridge.activeTitle + (bridge.activeDirty ? " *" : "") + " — Text Editor" : "Tinexus Text Editor")

    readonly property bool isDark: (typeof bridge === "undefined" || bridge.darkMode)
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accent: acc.primary
    readonly property color accentBtnText: acc.btn_text
    property bool findBarVisible: false
    property string findQuery: ""
    property bool findCaseSensitive: false
    property int matchCount: 0
    property int currentLine: 1
    property int currentColumn: 1
    property bool syncingFromBridge: false
    property int pendingCloseTabIndex: -1
    property string pendingCloseTabTitle: ""
    property bool pendingCloseWindow: false
    property bool allowForceQuit: false

    onClosing: function(close) {
        if (!allowForceQuit && typeof bridge !== "undefined" && bridge.hasDirtyTabs()) {
            close.accepted = false
            var idx = bridge.firstDirtyTabIndex()
            if (idx >= 0) {
                bridge.switchTab(idx)
                pendingCloseWindow = true
                pendingCloseTabIndex = idx
                pendingCloseTabTitle = bridge.activeTitle
            }
        }
    }

    function updateCursorLocation() {
        var pos = codeEditor.cursorPosition
        var txt = codeEditor.text
        if (pos < 0) pos = 0
        if (pos > txt.length) pos = txt.length
        var prefix = txt.slice(0, pos)
        var lastNl = prefix.lastIndexOf("\n")
        var lines = prefix.split("\n")
        currentLine = lines.length
        currentColumn = (lastNl === -1) ? (pos + 1) : (pos - lastNl)
    }

    function runFind(backward) {
        if (typeof bridge === "undefined" || !findQuery) {
            matchCount = 0
            return
        }
        matchCount = bridge.countOccurrences(findQuery, findCaseSensitive)
        var startPos = backward ? Math.max(0, codeEditor.selectionStart - 1) : codeEditor.selectionEnd
        var idx = bridge.findNext(findQuery, startPos, backward, findCaseSensitive)
        if (idx >= 0) {
            codeEditor.forceActiveFocus()
            codeEditor.select(idx, idx + findQuery.length)
            updateCursorLocation()
        }
    }

    Connections {
        target: bridge
        function onActiveContentChanged() {
            syncingFromBridge = true
            codeEditor.text = bridge.activeContent
            codeEditor.cursorPosition = 0
            updateCursorLocation()
            syncingFromBridge = false
            if (findBarVisible && findQuery) {
                matchCount = bridge.countOccurrences(findQuery, findCaseSensitive)
            }
        }
        function onCloseConfirmationRequested(index, title) {
            rootWindow.pendingCloseWindow = false
            rootWindow.pendingCloseTabIndex = index
            rootWindow.pendingCloseTabTitle = title
        }
    }

    // Global Keyboard Shortcuts
    Shortcut { sequence: "Ctrl+N"; onActivated: if (typeof bridge !== "undefined") bridge.newTab() }
    Shortcut { sequence: "Ctrl+O"; onActivated: if (typeof bridge !== "undefined") bridge.openFileDialog() }
    Shortcut { sequence: "Ctrl+S"; onActivated: if (typeof bridge !== "undefined") bridge.saveCurrent() }
    Shortcut { sequence: "Ctrl+Shift+S"; onActivated: if (typeof bridge !== "undefined") bridge.saveAsDialog() }
    Shortcut { sequence: "Ctrl+W"; onActivated: if (typeof bridge !== "undefined") bridge.closeTab(bridge.activeTabIndex) }
    Shortcut {
        sequence: "Ctrl+F"
        onActivated: {
            findBarVisible = true
            findInput.forceActiveFocus()
            findInput.selectAll()
        }
    }
    Shortcut { sequence: "Ctrl+="; onActivated: if (typeof bridge !== "undefined") bridge.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: if (typeof bridge !== "undefined") bridge.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: if (typeof bridge !== "undefined") bridge.resetZoom() }

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
        fillColor: rootWindow.pal.bgCanvas
        borderColor: rootWindow.pal.borderHairline
        borderWidth: isSharp ? 0 : 1

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ── Top Window Bar & Controls ─────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: rootWindow.isDark ? "#22211E" : rootWindow.pal.bgSidebar

                MouseArea {
                    anchors.fill: parent
                    onPressed: rootWindow.startSystemMove()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 10

                    Text {
                        text: (typeof bridge !== "undefined" ? bridge.activeTitle : "Untitled")
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: 260
                    }

                    Rectangle {
                        width: 7; height: 7; radius: 3.5
                        color: rootWindow.accent
                        visible: typeof bridge !== "undefined" && bridge.activeDirty
                    }

                    Item { Layout.fillWidth: true }

                    // Action Buttons
                    Row {
                        spacing: 6
                        Repeater {
                            model: [
                                { label: "New",    icon: "document-new",  act: "new" },
                                { label: "Open",   icon: "document-open", act: "open" },
                                { label: "Save",   icon: "document-save", act: "save" },
                                { label: "Find",   icon: "edit-find",     act: "find" }
                            ]
                            delegate: Rectangle {
                                height: 26
                                width: btnRow.implicitWidth + 16
                                radius: 6
                                color: tbBtnMouse.pressed
                                       ? rootWindow.pal.pressedFill
                                       : (tbBtnMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                border.color: rootWindow.pal.borderHairline
                                border.width: 1

                                Row {
                                    id: btnRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Image {
                                        width: 14; height: 14
                                        anchors.verticalCenter: parent.verticalCenter
                                        source: "image://tinexus/" + modelData.icon
                                        sourceSize: Qt.size(14, 14)
                                    }
                                    Text {
                                        text: modelData.label
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: rootWindow.pal.textPrimary
                                        font.pixelSize: 12
                                    }
                                }

                                MouseArea {
                                    id: tbBtnMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (modelData.act === "new") bridge.newTab()
                                        else if (modelData.act === "open") bridge.openFileDialog()
                                        else if (modelData.act === "save") bridge.saveCurrent()
                                        else if (modelData.act === "find") {
                                            rootWindow.findBarVisible = !rootWindow.findBarVisible
                                            if (rootWindow.findBarVisible) {
                                                findInput.forceActiveFocus()
                                                findInput.selectAll()
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    WindowControls {
                        targetWindow: rootWindow
                        isDark: rootWindow.isDark
                        accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                        Layout.leftMargin: 4
                    }
                }
            }

            // Hairline separator
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 1
                color: rootWindow.pal.borderHairline
            }

            // ── Document Tab Bar ──────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                color: rootWindow.pal.bgSidebar

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 4

                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        ScrollBar.vertical.policy: ScrollBar.AlwaysOff
                        ScrollBar.horizontal.policy: ScrollBar.AsNeeded

                        Row {
                            spacing: 4
                            height: parent.height

                            Repeater {
                                model: typeof bridge !== "undefined" ? bridge.tabs : []
                                delegate: Rectangle {
                                    height: 26
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(200, Math.max(110, tabLabel.implicitWidth + 46))
                                    radius: 6
                                    color: modelData.active
                                           ? rootWindow.pal.bgCard
                                           : (tabMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                    border.color: modelData.active ? rootWindow.pal.borderHairline : "transparent"
                                    border.width: 1

                                    MouseArea {
                                        id: tabMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: bridge.switchTab(index)
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 8
                                        spacing: 6

                                        Rectangle {
                                            width: 6; height: 6; radius: 3
                                            color: rootWindow.accent
                                            visible: modelData.dirty
                                        }

                                        Text {
                                            id: tabLabel
                                            Layout.fillWidth: true
                                            text: modelData.title
                                            color: modelData.active ? rootWindow.pal.textPrimary : rootWindow.pal.textSecondary
                                            font.pixelSize: 12
                                            font.weight: modelData.active ? Font.Medium : Font.Normal
                                            elide: Text.ElideMiddle
                                        }

                                        Text {
                                            text: "×"
                                            font.pixelSize: 13
                                            color: closeTabMouse.containsMouse ? rootWindow.pal.textPrimary : rootWindow.pal.textDisabled
                                            MouseArea {
                                                id: closeTabMouse
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: bridge.closeTab(index)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: 24; height: 24; radius: 6
                        color: addTabMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "+"
                            font.pixelSize: 15
                            color: rootWindow.pal.textSecondary
                        }
                        MouseArea {
                            id: addTabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: bridge.newTab()
                        }
                    }
                }
            }

            // ── Find Bar (Ctrl+F) ─────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: rootWindow.findBarVisible ? 38 : 0
                visible: rootWindow.findBarVisible
                color: rootWindow.pal.bgCard
                clip: true

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 240
                        Layout.preferredHeight: 26
                        radius: 6
                        color: rootWindow.isDark ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(26/255, 25/255, 23/255, 0.055)
                        border.color: findInput.activeFocus ? rootWindow.accent : rootWindow.pal.borderHairline
                        border.width: 1

                        TextInput {
                            id: findInput
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: TextInput.AlignVCenter
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 12
                            selectByMouse: true
                            clip: true
                            onTextChanged: {
                                rootWindow.findQuery = text
                                if (typeof bridge !== "undefined") {
                                    rootWindow.matchCount = bridge.countOccurrences(text, rootWindow.findCaseSensitive)
                                }
                            }
                            Keys.onReturnPressed: rootWindow.runFind(false)
                            Keys.onEscapePressed: {
                                rootWindow.findBarVisible = false
                                codeEditor.forceActiveFocus()
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Find in file..."
                                color: rootWindow.pal.textDisabled
                                font.pixelSize: 12
                                visible: !findInput.text
                            }
                        }
                    }

                    Text {
                        text: rootWindow.findQuery ? (rootWindow.matchCount + " matches") : ""
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 11
                    }

                    Rectangle {
                        height: 24
                        width: prevTxt.implicitWidth + 16
                        radius: 6
                        color: prevBtnMa.pressed ? rootWindow.pal.pressedFill : (prevBtnMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: prevTxt; anchors.centerIn: parent; text: "Prev"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea { id: prevBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.runFind(true) }
                    }

                    Rectangle {
                        height: 24
                        width: nextTxt.implicitWidth + 16
                        radius: 6
                        color: nextBtnMa.pressed ? rootWindow.pal.pressedFill : (nextBtnMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: nextTxt; anchors.centerIn: parent; text: "Next"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea { id: nextBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.runFind(false) }
                    }

                    Rectangle {
                        height: 24
                        width: caseTxt.implicitWidth + 16
                        radius: 6
                        color: rootWindow.findCaseSensitive ? rootWindow.accent : (caseBtnMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                        border.color: rootWindow.findCaseSensitive ? rootWindow.accent : rootWindow.pal.borderHairline
                        border.width: 1
                        Text {
                            id: caseTxt
                            anchors.centerIn: parent
                            text: "Aa"
                            color: rootWindow.findCaseSensitive ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                            font.pixelSize: 11
                            font.weight: rootWindow.findCaseSensitive ? Font.DemiBold : Font.Normal
                        }
                        MouseArea {
                            id: caseBtnMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                rootWindow.findCaseSensitive = !rootWindow.findCaseSensitive
                                if (typeof bridge !== "undefined") {
                                    rootWindow.matchCount = bridge.countOccurrences(rootWindow.findQuery, rootWindow.findCaseSensitive)
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: "×"
                        font.pixelSize: 16
                        color: rootWindow.pal.textSecondary
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                rootWindow.findBarVisible = false
                                codeEditor.forceActiveFocus()
                            }
                        }
                    }
                }
            }

            // ── Main Editor Surface (Gutter + Monospace TextArea) ─────────
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: rootWindow.pal.bgCanvas

                RowLayout {
                    anchors.fill: parent
                    spacing: 0

                    // Synchronized Line Numbers Gutter
                    Rectangle {
                        Layout.preferredWidth: 52
                        Layout.fillHeight: true
                        color: rootWindow.pal.bgSidebar
                        clip: true

                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: rootWindow.pal.borderHairline
                        }

                        Column {
                            id: gutterCol
                            x: 0
                            y: -editorFlickable.contentY + 10
                            width: parent.width - 10

                            Repeater {
                                model: Math.max(1, codeEditor.lineCount)
                                delegate: Text {
                                    width: parent.width
                                    height: Math.max(16, Math.round((typeof bridge !== "undefined" ? bridge.fontSize : 13) * 1.45))
                                    text: String(index + 1)
                                    horizontalAlignment: Text.AlignRight
                                    verticalAlignment: Text.AlignVCenter
                                    font.family: "JetBrains Mono"
                                    font.pixelSize: Math.max(10, (typeof bridge !== "undefined" ? bridge.fontSize : 13) - 1)
                                    color: (index + 1 === rootWindow.currentLine)
                                           ? rootWindow.pal.textPrimary
                                           : rootWindow.pal.textDisabled
                                }
                            }
                        }
                    }

                    // Scrollable Monospace Editor
                    Flickable {
                        id: editorFlickable
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: width
                        contentHeight: Math.max(height, codeEditor.implicitHeight + 24)
                        clip: true
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        TextArea {
                            id: codeEditor
                            width: editorFlickable.width
                            height: Math.max(editorFlickable.height, implicitHeight)
                            padding: 10
                            leftPadding: 14
                            rightPadding: 16
                            focus: true
                            selectByMouse: true
                            wrapMode: TextEdit.NoWrap
                            tabStopDistance: 32
                            background: null
                            color: rootWindow.pal.textPrimary
                            selectionColor: Qt.rgba(rootWindow.accent.r, rootWindow.accent.g, rootWindow.accent.b, rootWindow.isDark ? 0.35 : 0.22)
                            selectedTextColor: rootWindow.pal.textPrimary
                            font.family: "JetBrains Mono"
                            font.pixelSize: typeof bridge !== "undefined" ? bridge.fontSize : 13

                            Component.onCompleted: {
                                rootWindow.syncingFromBridge = true
                                if (typeof bridge !== "undefined") {
                                    text = bridge.activeContent
                                }
                                rootWindow.updateCursorLocation()
                                rootWindow.syncingFromBridge = false
                            }

                            onTextChanged: {
                                if (!rootWindow.syncingFromBridge && typeof bridge !== "undefined") {
                                    bridge.updateActiveContent(text)
                                }
                                rootWindow.updateCursorLocation()
                            }
                            onCursorPositionChanged: {
                                rootWindow.updateCursorLocation()
                                var rect = positionToRectangle(cursorPosition)
                                if (rect.y < editorFlickable.contentY) {
                                    editorFlickable.contentY = Math.max(0, rect.y - 12)
                                } else if (rect.y + rect.height > editorFlickable.contentY + editorFlickable.height) {
                                    editorFlickable.contentY = Math.min(
                                        Math.max(0, editorFlickable.contentHeight - editorFlickable.height),
                                        rect.y + rect.height - editorFlickable.height + 16)
                                }
                            }
                        }
                    }
                }
            }

            // ── Status Bar ────────────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 26
                color: rootWindow.pal.bgSidebar

                Rectangle {
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                    height: 1
                    color: rootWindow.pal.borderHairline
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 14

                    Text {
                        text: typeof bridge !== "undefined" && bridge.activeFilePath ? bridge.activeFilePath : "Unsaved buffer"
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }

                    Text {
                        text: typeof bridge !== "undefined" ? bridge.statusMessage : ""
                        color: rootWindow.accent
                        font.pixelSize: 11
                        visible: text.length > 0
                    }

                    Text {
                        text: "Ln " + rootWindow.currentLine + ", Col " + rootWindow.currentColumn
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 11
                    }

                    Text {
                        text: "UTF-8  •  " + (typeof bridge !== "undefined" ? bridge.fontSize : 13) + "px"
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 11
                    }
                }
            }
        }

        // ── Unsaved Changes Confirmation Overlay ──────────────────────
        Rectangle {
            id: confirmCloseOverlay
            anchors.fill: parent
            visible: rootWindow.pendingCloseTabIndex >= 0
            color: Qt.rgba(0, 0, 0, 0.45)
            z: 50

            MouseArea {
                anchors.fill: parent
                onClicked: {
                    rootWindow.pendingCloseTabIndex = -1
                    rootWindow.pendingCloseWindow = false
                    codeEditor.forceActiveFocus()
                }
            }

            Rectangle {
                anchors.centerIn: parent
                width: 380
                height: 164
                radius: 12
                color: rootWindow.pal.bgCard
                border.color: rootWindow.pal.borderHairline
                border.width: 1

                MouseArea { anchors.fill: parent }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 10

                    Text {
                        text: "Save changes to \"" + rootWindow.pendingCloseTabTitle + "\"?"
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }

                    Text {
                        text: "Your unsaved edits will be permanently lost if you close without saving."
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    Item { Layout.fillHeight: true }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Item { Layout.fillWidth: true }

                        Rectangle {
                            height: 30
                            width: cancelBtnTxt.implicitWidth + 20
                            radius: 7
                            color: cancelBtnMa.pressed ? rootWindow.pal.pressedFill : (cancelBtnMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1
                            Text { id: cancelBtnTxt; anchors.centerIn: parent; text: "Cancel"; color: rootWindow.pal.textPrimary; font.pixelSize: 12 }
                            MouseArea {
                                id: cancelBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    rootWindow.pendingCloseTabIndex = -1
                                    rootWindow.pendingCloseWindow = false
                                    codeEditor.forceActiveFocus()
                                }
                            }
                        }

                        Rectangle {
                            height: 30
                            width: discardBtnTxt.implicitWidth + 20
                            radius: 7
                            color: discardBtnMa.pressed ? "#B91C1C" : (discardBtnMa.containsMouse ? "#DC2626" : rootWindow.pal.hoverFill)
                            border.color: discardBtnMa.containsMouse ? "#DC2626" : rootWindow.pal.borderHairline
                            border.width: 1
                            Text {
                                id: discardBtnTxt; anchors.centerIn: parent; text: "Discard"
                                color: discardBtnMa.containsMouse ? "#FFFFFF" : rootWindow.pal.error
                                font.pixelSize: 12; font.weight: Font.Medium
                            }
                            MouseArea {
                                id: discardBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    var idx = rootWindow.pendingCloseTabIndex
                                    var quitAfter = rootWindow.pendingCloseWindow
                                    rootWindow.pendingCloseTabIndex = -1
                                    rootWindow.pendingCloseWindow = false
                                    if (typeof bridge !== "undefined") {
                                        bridge.forceCloseTab(idx)
                                        if (quitAfter) {
                                            if (bridge.hasDirtyTabs()) {
                                                var nextIdx = bridge.firstDirtyTabIndex()
                                                bridge.switchTab(nextIdx)
                                                rootWindow.pendingCloseWindow = true
                                                rootWindow.pendingCloseTabIndex = nextIdx
                                                rootWindow.pendingCloseTabTitle = bridge.activeTitle
                                            } else {
                                                rootWindow.allowForceQuit = true
                                                rootWindow.close()
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            height: 30
                            width: saveBtnTxt.implicitWidth + 22
                            radius: 7
                            color: saveBtnMa.pressed ? Qt.darker(rootWindow.accent, 1.1) : rootWindow.accent
                            Text { id: saveBtnTxt; anchors.centerIn: parent; text: "Save"; color: rootWindow.accentBtnText; font.pixelSize: 12; font.weight: Font.DemiBold }
                            MouseArea {
                                id: saveBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    var idx = rootWindow.pendingCloseTabIndex
                                    var quitAfter = rootWindow.pendingCloseWindow
                                    rootWindow.pendingCloseTabIndex = -1
                                    rootWindow.pendingCloseWindow = false
                                    if (typeof bridge !== "undefined" && bridge.saveAndCloseTab(idx) && quitAfter) {
                                        if (bridge.hasDirtyTabs()) {
                                            var nextIdx = bridge.firstDirtyTabIndex()
                                            bridge.switchTab(nextIdx)
                                            rootWindow.pendingCloseWindow = true
                                            rootWindow.pendingCloseTabIndex = nextIdx
                                            rootWindow.pendingCloseTabTitle = bridge.activeTitle
                                        } else {
                                            rootWindow.allowForceQuit = true
                                            rootWindow.close()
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
}
