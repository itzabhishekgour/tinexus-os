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
    readonly property string iconTint: encodeURIComponent(pal.textPrimary)
    readonly property bool modalBlocking: confirmCloseOverlay.open || goToLineModal.open || fileChooserOpen
    property bool fileChooserOpen: false
    property string fileChooserKind: "open" // open | save
    readonly property bool hasQmlChooser: (typeof chooserBridge !== "undefined" && chooserBridge && typeof tinexusChooserQmlUrl !== "undefined" && String(tinexusChooserQmlUrl).length > 0)
    property bool findBarVisible: false
    property bool replaceRowVisible: false
    property bool wordWrapEnabled: false
    property bool goToLineOpen: false
    property string findQuery: ""
    property string replaceQuery: ""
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
            return
        }
        // Close any separate child windows so the process never lingers with an orphaned dialog.
        if (fileChooserOpen) {
            fileChooserOpen = false
            if (typeof chooserBridge !== "undefined" && chooserBridge) chooserBridge.cancel()
        }
        if (editorAboutWin.visible) editorAboutWin.close()
    }

    function updateCursorLocation() {
        let pos = codeEditor.cursorPosition
        const txt = codeEditor.text
        if (pos < 0) pos = 0
        if (pos > txt.length) pos = txt.length
        let line = 1
        let lastNl = -1
        for (let i = 0; i < pos; ++i) {
            if (txt.charCodeAt(i) === 10) {
                ++line
                lastNl = i
            }
        }
        currentLine = line
        currentColumn = (lastNl === -1) ? (pos + 1) : (pos - lastNl)
    }

    function runFind(backward, keepFindFocus) {
        if (typeof bridge === "undefined" || !findQuery) {
            matchCount = 0
            return
        }
        matchCount = bridge.countOccurrences(findQuery, findCaseSensitive)
        // Pass -1 when backward at offset 0 so findNext wraps cleanly to the last match.
        const startPos = backward ? (codeEditor.selectionStart - 1) : codeEditor.selectionEnd
        const idx = bridge.findNext(findQuery, startPos, backward, findCaseSensitive)
        if (idx >= 0) {
            codeEditor.select(idx, idx + findQuery.length)
            updateCursorLocation()
            const rect = codeEditor.positionToRectangle(idx)
            if (rect.y < editorFlickable.contentY || rect.y + rect.height > editorFlickable.contentY + editorFlickable.height) {
                editorFlickable.contentY = Math.max(0, rect.y - 40)
            }
            if (!keepFindFocus) {
                codeEditor.forceActiveFocus()
            }
        }
    }

    function replaceCurrentMatch() {
        if (typeof bridge === "undefined" || bridge.activeReadOnly || !findQuery) return
        const sel = codeEditor.selectedText
        const matchOk = findCaseSensitive ? (sel === findQuery) : (sel.toLowerCase() === findQuery.toLowerCase())
        if (matchOk) {
            codeEditor.remove(codeEditor.selectionStart, codeEditor.selectionEnd)
            codeEditor.insert(codeEditor.cursorPosition, replaceQuery)
        }
        runFind(false, true)
    }

    function jumpToLine(lineNumber) {
        const txt = codeEditor.text
        const target = Math.max(1, lineNumber)
        let cur = 1
        let pos = 0
        while (cur < target && pos < txt.length) {
            const nl = txt.indexOf("\n", pos)
            if (nl < 0) { pos = txt.length; break }
            pos = nl + 1
            ++cur
        }
        codeEditor.cursorPosition = pos
        updateCursorLocation()
        const rect = codeEditor.positionToRectangle(pos)
        editorFlickable.contentY = Math.max(0, rect.y - editorFlickable.height * 0.35)
        codeEditor.forceActiveFocus()
    }

    Connections {
        target: (typeof bridge !== "undefined" && bridge) ? bridge : null
        function onActiveContentChanged() {
            syncingFromBridge = true
            codeEditor.text = bridge.activeContent
            const restorePos = Math.max(0, Math.min(codeEditor.text.length, bridge.activeCursorPosition))
            codeEditor.cursorPosition = restorePos
            updateCursorLocation()
            syncingFromBridge = false
            if (findBarVisible && findQuery) {
                matchCount = bridge.countOccurrences(findQuery, findCaseSensitive)
            } else {
                matchCount = 0
            }
        }
        function onCloseConfirmationRequested(index, title) {
            if (rootWindow.pendingCloseWindow) return
            rootWindow.pendingCloseTabIndex = index
            rootWindow.pendingCloseTabTitle = title
            saveModalBtn.forceActiveFocus()
        }
        function onShowOpenChooserRequested(startDir) {
            if (chooserLoader.status === Loader.Error || !rootWindow.hasQmlChooser) {
                bridge.openFileWithFallback()
                return
            }
            rootWindow.fileChooserKind = "open"
            chooserBridge.configureOpen(
                "Open File",
                startDir,
                "All Files (*);;Text & Code (*.txt *.md *.json *.toml *.yaml *.yml *.sh *.py *.cpp *.hpp *.c *.h *.qml)",
                false)
            rootWindow.fileChooserOpen = true
        }
        function onShowSaveChooserRequested(startPath) {
            if (chooserLoader.status === Loader.Error || !rootWindow.hasQmlChooser) {
                bridge.saveAsWithFallback()
                return
            }
            rootWindow.fileChooserKind = "save"
            chooserBridge.configureSave(
                "Save File As",
                startPath,
                "All Files (*);;Text Files (*.txt *.md *.json *.toml *.sh *.py *.cpp *.hpp)")
            rootWindow.fileChooserOpen = true
        }
    }

    Connections {
        target: (typeof chooserBridge !== "undefined" && chooserBridge) ? chooserBridge : null
        function onAccepted(paths) {
            if (!rootWindow.fileChooserOpen) return
            rootWindow.fileChooserOpen = false
            if (paths && paths.length > 0 && typeof bridge !== "undefined") {
                if (rootWindow.fileChooserKind === "save") bridge.completeSaveChooser(paths[0])
                else bridge.openFile(paths[0])
            }
            codeEditor.forceActiveFocus()
        }
        function onCancelled() {
            if (!rootWindow.fileChooserOpen) return
            rootWindow.fileChooserOpen = false
            codeEditor.forceActiveFocus()
        }
    }

    Component.onCompleted: {
        if (typeof bridge !== "undefined" && rootWindow.hasQmlChooser) {
            bridge.enableQmlChooser(true)
        }
    }

    // Global Keyboard Shortcuts (blocked while any modal is open)
    Shortcut { sequence: "Ctrl+N"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.newTab() }
    Shortcut { sequence: "Ctrl+O"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.openFileDialog() }
    Shortcut { sequence: "Ctrl+S"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.saveCurrent() }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.saveAsDialog() }
    Shortcut { sequence: "Ctrl+W"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.closeTab(bridge.activeTabIndex) }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: !rootWindow.modalBlocking
        onActivated: {
            findBarVisible = true
            if (typeof bridge !== "undefined" && findQuery) {
                matchCount = bridge.countOccurrences(findQuery, findCaseSensitive)
            }
            findInput.forceActiveFocus()
            findInput.selectAll()
        }
    }
    Shortcut {
        sequence: "Ctrl+H"
        enabled: !rootWindow.modalBlocking
        onActivated: {
            findBarVisible = true
            replaceRowVisible = true
            if (typeof bridge !== "undefined" && findQuery) {
                matchCount = bridge.countOccurrences(findQuery, findCaseSensitive)
            }
            findInput.forceActiveFocus()
            findInput.selectAll()
        }
    }
    Shortcut {
        sequence: "Ctrl+G"
        enabled: !rootWindow.modalBlocking
        onActivated: {
            goToLineInput.text = String(rootWindow.currentLine)
            goToLineOpen = true
            goToLineInput.forceActiveFocus()
            goToLineInput.selectAll()
        }
    }
    Shortcut {
        sequence: "Alt+Z"
        enabled: !rootWindow.modalBlocking
        onActivated: rootWindow.wordWrapEnabled = !rootWindow.wordWrapEnabled
    }
    Shortcut { sequence: "Ctrl+="; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; enabled: !rootWindow.modalBlocking; onActivated: if (typeof bridge !== "undefined") bridge.resetZoom() }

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
                color: rootWindow.pal.ssdTitleBg

                MouseArea {
                    anchors.fill: parent
                    onPressed: rootWindow.startSystemMove()
                    onDoubleClicked: {
                        if (rootWindow.visibility === Window.Maximized) rootWindow.showNormal()
                        else rootWindow.showMaximized()
                    }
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
                                { label: "Find",   icon: "edit-find",     act: "find" },
                                { label: "Wrap",   icon: "",              act: "wrap" },
                                { label: "About",  icon: "",              act: "about" }
                            ]
                            delegate: Rectangle {
                                id: tbBtn
                                readonly property bool toggled: modelData.act === "wrap" && rootWindow.wordWrapEnabled
                                height: 26
                                width: btnRow.implicitWidth + 16
                                radius: 6
                                color: tbBtnMouse.pressed
                                       ? rootWindow.pal.pressedFill
                                       : (toggled ? rootWindow.acc.selected_tint : (tbBtnMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"))
                                border.color: toggled ? rootWindow.accent : rootWindow.pal.borderHairline
                                border.width: 1

                                Row {
                                    id: btnRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Image {
                                        visible: modelData.icon !== ""
                                        width: 14; height: 14
                                        anchors.verticalCenter: parent.verticalCenter
                                        source: modelData.icon ? ("image://tinexus/" + modelData.icon + "?color=" + rootWindow.iconTint) : ""
                                        sourceSize: Qt.size(Math.round(14 * Screen.devicePixelRatio), Math.round(14 * Screen.devicePixelRatio))
                                    }
                                    Text {
                                        text: modelData.label
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: tbBtn.toggled ? rootWindow.accent : rootWindow.pal.textPrimary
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
                                        else if (modelData.act === "wrap") rootWindow.wordWrapEnabled = !rootWindow.wordWrapEnabled
                                        else if (modelData.act === "about") editorAboutWin.present()
                                        else if (modelData.act === "find") {
                                            rootWindow.findBarVisible = !rootWindow.findBarVisible
                                            if (rootWindow.findBarVisible) {
                                                if (typeof bridge !== "undefined" && rootWindow.findQuery) {
                                                    rootWindow.matchCount = bridge.countOccurrences(rootWindow.findQuery, rootWindow.findCaseSensitive)
                                                }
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
                                    TextMetrics {
                                        id: tabMetrics
                                        font.pixelSize: 12
                                        font.weight: modelData.active ? Font.Medium : Font.Normal
                                        text: modelData.title
                                    }
                                    width: Math.min(200, Math.max(110, tabMetrics.width + 46))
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
                                            textFormat: Text.PlainText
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

            // ── Crash / Forced Shutdown Recovery Banner ────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: (typeof bridge !== "undefined" && bridge.recoveryAvailable) ? 38 : 0
                visible: typeof bridge !== "undefined" && bridge.recoveryAvailable
                color: rootWindow.isDark ? "#2A251A" : "#FEF3C7"
                border.color: rootWindow.isDark ? "#5C4B24" : "#F59E0B"
                border.width: 1
                clip: true

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 10

                    Text {
                        text: (typeof bridge !== "undefined" && bridge.recoveryCount === 1)
                              ? "Found 1 unsaved tab from an interrupted session."
                              : ("Found " + ((typeof bridge !== "undefined") ? bridge.recoveryCount : 0) + " unsaved tabs from an interrupted session.")
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 12
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        height: 24
                        width: discardRecTxt.implicitWidth + 16
                        radius: 6
                        color: discardRecMa.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: discardRecTxt; anchors.centerIn: parent; text: "Discard"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea { id: discardRecMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: bridge.discardRecoveryTabs() }
                    }

                    Rectangle {
                        height: 24
                        width: restoreRecTxt.implicitWidth + 16
                        radius: 6
                        color: rootWindow.accent
                        Text { id: restoreRecTxt; anchors.centerIn: parent; text: "Restore"; color: rootWindow.acc.btn_text; font.pixelSize: 11; font.weight: Font.DemiBold }
                        MouseArea { anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: bridge.restoreRecoveryTabs() }
                    }
                }
            }

            // ── Find & Replace Bar (Ctrl+F / Ctrl+H) ──────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: rootWindow.findBarVisible ? (rootWindow.replaceRowVisible ? 74 : 38) : 0
                visible: rootWindow.findBarVisible
                color: rootWindow.pal.bgCard
                clip: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.topMargin: 6
                    anchors.bottomMargin: 6
                    spacing: 6

                RowLayout {
                    Layout.fillWidth: true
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
                            Keys.onReturnPressed: rootWindow.runFind(false, true)
                            Keys.onEnterPressed: rootWindow.runFind(false, true)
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
                        MouseArea { id: prevBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.runFind(true, true) }
                    }

                    Rectangle {
                        height: 24
                        width: nextTxt.implicitWidth + 16
                        radius: 6
                        color: nextBtnMa.pressed ? rootWindow.pal.pressedFill : (nextBtnMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: nextTxt; anchors.centerIn: parent; text: "Next"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea { id: nextBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.runFind(false, true) }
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

                    Rectangle {
                        height: 24
                        width: repToggleTxt.implicitWidth + 14
                        radius: 6
                        color: rootWindow.replaceRowVisible ? rootWindow.acc.selected_tint : (repToggleMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                        border.color: rootWindow.replaceRowVisible ? rootWindow.accent : rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: repToggleTxt; anchors.centerIn: parent; text: "Replace"; color: rootWindow.replaceRowVisible ? rootWindow.accent : rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea {
                            id: repToggleMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: rootWindow.replaceRowVisible = !rootWindow.replaceRowVisible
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

                // Replace Row
                RowLayout {
                    Layout.fillWidth: true
                    visible: rootWindow.replaceRowVisible
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 240
                        Layout.preferredHeight: 26
                        radius: 6
                        color: rootWindow.isDark ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(26/255, 25/255, 23/255, 0.055)
                        border.color: replaceInput.activeFocus ? rootWindow.accent : rootWindow.pal.borderHairline
                        border.width: 1

                        TextInput {
                            id: replaceInput
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: TextInput.AlignVCenter
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 12
                            selectByMouse: true
                            clip: true
                            onTextChanged: rootWindow.replaceQuery = text
                            Keys.onReturnPressed: rootWindow.replaceCurrentMatch()
                            Keys.onEnterPressed: rootWindow.replaceCurrentMatch()
                            Keys.onEscapePressed: {
                                rootWindow.findBarVisible = false
                                codeEditor.forceActiveFocus()
                            }
                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Replace with..."
                                color: rootWindow.pal.textDisabled
                                font.pixelSize: 12
                                visible: !replaceInput.text
                            }
                        }
                    }

                    Rectangle {
                        height: 24
                        width: repOneTxt.implicitWidth + 16
                        radius: 6
                        opacity: (typeof bridge !== "undefined" && !bridge.activeReadOnly && rootWindow.findQuery) ? 1.0 : 0.45
                        color: repOneMa.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: repOneTxt; anchors.centerIn: parent; text: "Replace"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea { id: repOneMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.replaceCurrentMatch() }
                    }

                    Rectangle {
                        height: 24
                        width: repAllTxt.implicitWidth + 16
                        radius: 6
                        opacity: (typeof bridge !== "undefined" && !bridge.activeReadOnly && rootWindow.findQuery) ? 1.0 : 0.45
                        color: repAllMa.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text { id: repAllTxt; anchors.centerIn: parent; text: "Replace All"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                        MouseArea {
                            id: repAllMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined" && rootWindow.findQuery) {
                                    bridge.replaceAll(rootWindow.findQuery, rootWindow.replaceQuery, rootWindow.findCaseSensitive)
                                    rootWindow.matchCount = bridge.countOccurrences(rootWindow.findQuery, rootWindow.findCaseSensitive)
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
                }
            }

            // ── Data-Safety Banner (Binary Read-Only / External Change) ──
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                visible: typeof bridge !== "undefined" && (bridge.activeBinary || bridge.activeExternalModified || bridge.activeExternalDeleted)
                color: Qt.rgba(rootWindow.pal.warning.r, rootWindow.pal.warning.g, rootWindow.pal.warning.b, rootWindow.isDark ? 0.16 : 0.12)

                Rectangle {
                    anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right
                    height: 1; color: rootWindow.pal.borderHairline
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        color: rootWindow.pal.textPrimary
                        text: {
                            if (typeof bridge === "undefined") return ""
                            if (bridge.activeBinary) return "Binary file opened read-only to prevent data loss. Use Save As to write a copy."
                            if (bridge.activeExternalDeleted) return "This file was deleted or moved outside Text Editor."
                            if (bridge.activeExternalModified) return "This file changed on disk outside Text Editor."
                            return ""
                        }
                    }

                    Rectangle {
                        visible: typeof bridge !== "undefined" && bridge.activeExternalModified
                        Layout.preferredHeight: 22
                        Layout.preferredWidth: reloadTxt.implicitWidth + 16
                        radius: 5
                        color: reloadMa.containsMouse ? rootWindow.accent : rootWindow.pal.bgCard
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text {
                            id: reloadTxt
                            anchors.centerIn: parent
                            text: "Reload"
                            font.pixelSize: 11
                            color: reloadMa.containsMouse ? rootWindow.accentBtnText : rootWindow.pal.textPrimary
                        }
                        MouseArea {
                            id: reloadMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.reloadActiveFile()
                        }
                    }

                    Rectangle {
                        visible: typeof bridge !== "undefined" && (bridge.activeExternalModified || bridge.activeExternalDeleted)
                        Layout.preferredHeight: 22
                        Layout.preferredWidth: keepTxt.implicitWidth + 16
                        radius: 5
                        color: keepMa.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                        border.color: rootWindow.pal.borderHairline
                        border.width: 1
                        Text {
                            id: keepTxt
                            anchors.centerIn: parent
                            text: "Keep Mine"
                            font.pixelSize: 11
                            color: rootWindow.pal.textPrimary
                        }
                        MouseArea {
                            id: keepMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (typeof bridge !== "undefined") bridge.dismissExternalChange()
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

                    // Synchronized Line Numbers Gutter (virtualized, exact line spacing)
                    Rectangle {
                        id: gutterRect
                        readonly property int digits: Math.max(2, String(Math.max(1, codeEditor.lineCount)).length)
                        readonly property real lineH: editorFontMetrics.lineSpacing
                        readonly property int firstVisibleLine: Math.max(0, Math.floor((editorFlickable.contentY - 10) / Math.max(1, lineH)))
                        readonly property int visibleLineCount: Math.ceil(editorFlickable.height / Math.max(1, lineH)) + 2
                        Layout.preferredWidth: Math.max(44, digits * Math.ceil(editorFontMetrics.averageCharacterWidth) + 22)
                        Layout.fillHeight: true
                        color: rootWindow.pal.bgSidebar
                        clip: true

                        FontMetrics {
                            id: editorFontMetrics
                            font: codeEditor.font
                        }

                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: rootWindow.pal.borderHairline
                        }

                        Item {
                            anchors.fill: parent
                            Repeater {
                                model: gutterRect.visibleLineCount
                                delegate: Text {
                                    readonly property int lineIdx: gutterRect.firstVisibleLine + index
                                    visible: lineIdx < Math.max(1, codeEditor.lineCount)
                                    x: 0
                                    y: 10 + lineIdx * gutterRect.lineH - editorFlickable.contentY
                                    width: gutterRect.width - 10
                                    height: gutterRect.lineH
                                    text: String(lineIdx + 1)
                                    horizontalAlignment: Text.AlignRight
                                    verticalAlignment: Text.AlignVCenter
                                    font.family: codeEditor.font.family
                                    font.pixelSize: Math.max(10, codeEditor.font.pixelSize - 1)
                                    color: (lineIdx + 1 === rootWindow.currentLine)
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
                        contentWidth: rootWindow.wordWrapEnabled ? width : Math.max(width, codeEditor.implicitWidth + 24)
                        contentHeight: Math.max(height, codeEditor.implicitHeight + 24)
                        clip: true
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        ScrollBar.horizontal: ScrollBar { policy: rootWindow.wordWrapEnabled ? ScrollBar.AlwaysOff : ScrollBar.AsNeeded }

                        TextArea {
                            id: codeEditor
                            width: rootWindow.wordWrapEnabled ? editorFlickable.width : Math.max(editorFlickable.width, implicitWidth)
                            height: Math.max(editorFlickable.height, implicitHeight)
                            padding: 10
                            leftPadding: 14
                            rightPadding: 16
                            focus: true
                            readOnly: typeof bridge !== "undefined" && bridge.activeReadOnly
                            selectByMouse: true
                            wrapMode: rootWindow.wordWrapEnabled ? TextEdit.WrapAtWordBoundaryOrAnywhere : TextEdit.NoWrap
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
                                if (!rootWindow.syncingFromBridge && typeof bridge !== "undefined") {
                                    bridge.setActiveCursorPosition(cursorPosition)
                                }
                                rootWindow.updateCursorLocation()
                                const rect = positionToRectangle(cursorPosition)
                                if (rect.y < editorFlickable.contentY) {
                                    editorFlickable.contentY = Math.max(0, rect.y - 12)
                                } else if (rect.y + rect.height > editorFlickable.contentY + editorFlickable.height) {
                                    editorFlickable.contentY = Math.min(
                                        Math.max(0, editorFlickable.contentHeight - editorFlickable.height),
                                        rect.y + rect.height - editorFlickable.height + 16)
                                }
                                if (rect.x < editorFlickable.contentX) {
                                    editorFlickable.contentX = Math.max(0, rect.x - 16)
                                } else if (rect.x + 24 > editorFlickable.contentX + editorFlickable.width) {
                                    editorFlickable.contentX = Math.min(
                                        Math.max(0, editorFlickable.contentWidth - editorFlickable.width),
                                        rect.x - editorFlickable.width + 32)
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
                        textFormat: Text.PlainText
                        text: typeof bridge !== "undefined" && bridge.activeFilePath ? bridge.activeFilePath : "Unsaved buffer"
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }

                    Text {
                        text: typeof bridge !== "undefined" ? bridge.statusMessage : ""
                        textFormat: Text.PlainText
                        color: (typeof bridge !== "undefined" && bridge.statusIsError) ? rootWindow.pal.error : rootWindow.accent
                        font.pixelSize: 11
                        visible: text.length > 0
                    }

                    Text {
                        text: "Ln " + rootWindow.currentLine + ", Col " + rootWindow.currentColumn
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 11
                    }

                    Text {
                        textFormat: Text.PlainText
                        text: (typeof bridge !== "undefined" ? (bridge.activeEncodingLabel + "  •  " + bridge.activeLineEndingLabel) : "UTF-8  •  LF")
                              + "  •  " + (typeof bridge !== "undefined" ? bridge.fontSize : 13) + "px"
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 11
                    }
                }
            }
        }

        // ── Unsaved Changes Confirmation Overlay ──────────────────────
        BaseModal {
            id: confirmCloseOverlay
            open: rootWindow.pendingCloseTabIndex >= 0
            z: 200
            scrimOpacity: 0.45
            cardWidth: 380
            cardHeight: 164
            cardRadius: 12
            onCloseRequested: {
                rootWindow.pendingCloseTabIndex = -1
                rootWindow.pendingCloseWindow = false
            }
            onClosed: codeEditor.forceActiveFocus()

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
                            id: cancelModalBtn
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: "Cancel"
                            height: 30
                            width: cancelBtnTxt.implicitWidth + 20
                            radius: 7
                            color: cancelBtnMa.pressed ? rootWindow.pal.pressedFill : (cancelBtnMa.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                            border.color: activeFocus ? rootWindow.accent : rootWindow.pal.borderHairline
                            border.width: activeFocus ? 2 : 1
                            function activate() {
                                rootWindow.pendingCloseTabIndex = -1
                                rootWindow.pendingCloseWindow = false
                                codeEditor.forceActiveFocus()
                            }
                            Keys.onReturnPressed: activate()
                            Keys.onEnterPressed: activate()
                            Keys.onSpacePressed: activate()
                            Text { id: cancelBtnTxt; anchors.centerIn: parent; text: "Cancel"; color: rootWindow.pal.textPrimary; font.pixelSize: 12 }
                            MouseArea {
                                id: cancelBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: cancelModalBtn.activate()
                            }
                        }

                        Rectangle {
                            id: discardModalBtn
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: "Discard changes"
                            height: 30
                            width: discardBtnTxt.implicitWidth + 20
                            radius: 7
                            color: discardBtnMa.pressed ? "#B91C1C" : (discardBtnMa.containsMouse ? "#DC2626" : rootWindow.pal.hoverFill)
                            border.color: activeFocus ? rootWindow.accent : (discardBtnMa.containsMouse ? "#DC2626" : rootWindow.pal.borderHairline)
                            border.width: activeFocus ? 2 : 1
                            function activate() {
                                const idx = rootWindow.pendingCloseTabIndex
                                const quitAfter = rootWindow.pendingCloseWindow
                                rootWindow.pendingCloseTabIndex = -1
                                rootWindow.pendingCloseWindow = false
                                if (typeof bridge !== "undefined") {
                                    bridge.forceCloseTab(idx)
                                    if (quitAfter) {
                                        if (bridge.hasDirtyTabs()) {
                                            const nextIdx = bridge.firstDirtyTabIndex()
                                            bridge.switchTab(nextIdx)
                                            rootWindow.pendingCloseWindow = true
                                            rootWindow.pendingCloseTabIndex = nextIdx
                                            rootWindow.pendingCloseTabTitle = bridge.activeTitle
                                            saveModalBtn.forceActiveFocus()
                                        } else {
                                            rootWindow.allowForceQuit = true
                                            rootWindow.close()
                                        }
                                    }
                                }
                            }
                            Keys.onReturnPressed: activate()
                            Keys.onEnterPressed: activate()
                            Keys.onSpacePressed: activate()
                            Text {
                                id: discardBtnTxt; anchors.centerIn: parent; text: "Discard"
                                color: discardBtnMa.containsMouse ? "#FFFFFF" : rootWindow.pal.error
                                font.pixelSize: 12; font.weight: Font.Medium
                            }
                            MouseArea {
                                id: discardBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: discardModalBtn.activate()
                            }
                        }

                        Rectangle {
                            id: saveModalBtn
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: "Save changes"
                            height: 30
                            width: saveBtnTxt.implicitWidth + 22
                            radius: 7
                            color: saveBtnMa.pressed ? Qt.darker(rootWindow.accent, 1.1) : rootWindow.accent
                            border.color: activeFocus ? rootWindow.pal.textPrimary : "transparent"
                            border.width: activeFocus ? 1.5 : 0
                            function activate() {
                                const idx = rootWindow.pendingCloseTabIndex
                                const quitAfter = rootWindow.pendingCloseWindow
                                rootWindow.pendingCloseTabIndex = -1
                                rootWindow.pendingCloseWindow = false
                                if (typeof bridge !== "undefined" && bridge.saveAndCloseTab(idx) && quitAfter) {
                                    if (bridge.hasDirtyTabs()) {
                                        const nextIdx = bridge.firstDirtyTabIndex()
                                        bridge.switchTab(nextIdx)
                                        rootWindow.pendingCloseWindow = true
                                        rootWindow.pendingCloseTabIndex = nextIdx
                                        rootWindow.pendingCloseTabTitle = bridge.activeTitle
                                        saveModalBtn.forceActiveFocus()
                                    } else {
                                        rootWindow.allowForceQuit = true
                                        rootWindow.close()
                                    }
                                }
                            }
                            Keys.onReturnPressed: activate()
                            Keys.onEnterPressed: activate()
                            Keys.onSpacePressed: activate()
                            Text { id: saveBtnTxt; anchors.centerIn: parent; text: "Save"; color: rootWindow.accentBtnText; font.pixelSize: 12; font.weight: Font.DemiBold }
                            MouseArea {
                                id: saveBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: saveModalBtn.activate()
                            }
                        }
                    }
            }
        }

        // ── Go to Line Modal (Ctrl+G) ─────────────────────────────────
        BaseModal {
            id: goToLineModal
            open: rootWindow.goToLineOpen
            z: 205
            scrimOpacity: 0.40
            cardWidth: 320
            cardHeight: 132
            cardRadius: 12
            onCloseRequested: rootWindow.goToLineOpen = false
            onClosed: codeEditor.forceActiveFocus()

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                Text {
                    text: "Go to Line"
                    color: rootWindow.pal.textPrimary
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    radius: 6
                    color: rootWindow.isDark ? Qt.rgba(0, 0, 0, 0.30) : Qt.rgba(26/255, 25/255, 23/255, 0.055)
                    border.color: goToLineInput.activeFocus ? rootWindow.accent : rootWindow.pal.borderHairline
                    border.width: 1

                    TextInput {
                        id: goToLineInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 13
                        validator: IntValidator { bottom: 1; top: 10000000 }
                        function submit() {
                            const ln = parseInt(text, 10)
                            rootWindow.goToLineOpen = false
                            if (!isNaN(ln) && ln >= 1) rootWindow.jumpToLine(ln)
                        }
                        Keys.onReturnPressed: submit()
                        Keys.onEnterPressed: submit()
                        Keys.onEscapePressed: rootWindow.goToLineOpen = false
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        height: 28; width: 68; radius: 6
                        color: rootWindow.pal.hoverFill
                        border.color: rootWindow.pal.borderHairline; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: rootWindow.pal.textPrimary; font.pixelSize: 12 }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: rootWindow.goToLineOpen = false }
                    }
                    Rectangle {
                        height: 28; width: 58; radius: 6
                        color: rootWindow.accent
                        Text { anchors.centerIn: parent; text: "Go"; color: rootWindow.accentBtnText; font.pixelSize: 12; font.weight: Font.DemiBold }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                const ln = parseInt(goToLineInput.text, 10)
                                rootWindow.goToLineOpen = false
                                if (!isNaN(ln) && ln >= 1) rootWindow.jumpToLine(ln)
                            }
                        }
                    }
                }
            }
        }

        // ── Drag-and-Drop File Open ───────────────────────────────────
        DropArea {
            anchors.fill: parent
            z: 10
            onDropped: function(drop) {
                if (typeof bridge === "undefined" || !drop.hasUrls) return
                for (let i = 0; i < drop.urls.length; ++i) {
                    const u = String(drop.urls[i])
                    if (u.startsWith("file://")) {
                        bridge.openFile(decodeURIComponent(u.slice(7)))
                    }
                }
                drop.acceptProposedAction()
            }
        }

        // ── Shared Separate Modal Tinexus File Chooser Window (QFileDialog fallback) ──
        Loader {
            id: chooserLoader
            active: rootWindow.hasQmlChooser
            source: rootWindow.hasQmlChooser ? tinexusChooserQmlUrl : ""
            onLoaded: {
                if (item) {
                    item.ownerWindow = rootWindow
                    item.fcBridge = chooserBridge
                    item.modalEnabled = true
                    item.isDark = Qt.binding(function() { return rootWindow.isDark })
                    item.accentIndex = Qt.binding(function() { return (typeof bridge !== "undefined") ? bridge.accentIndex : 0 })
                    item.visible = Qt.binding(function() { return rootWindow.fileChooserOpen })
                }
            }
            onStatusChanged: {
                if (status === Loader.Error && typeof bridge !== "undefined") {
                    rootWindow.fileChooserOpen = false
                    if (rootWindow.fileChooserKind === "save") bridge.saveAsWithFallback()
                    else bridge.openFileWithFallback()
                }
            }
        }

        WindowResizeEdges {
            targetWindow: rootWindow
        }
    }

    TinexusAboutWindow {
        id: editorAboutWin
        appWin: rootWindow
        appName: "Tinexus Text Editor"
        appIcon: "tinexus-edit"
        appVersion: (typeof bridge !== "undefined" && bridge) ? bridge.appVersion : "0.1.0"
        appDescription: "Fast, safe plain-text and code editor for Tinexus OS."
        appLicense: "GPL-2.0-or-later"
        isDark: rootWindow.isDark
        accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
        whatsNewGroups: (typeof bridge !== "undefined" && bridge && bridge.whatsNewEntries) ? bridge.whatsNewEntries : []
    }
}
