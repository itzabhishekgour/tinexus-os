import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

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
    readonly property color accent: (typeof bridge !== "undefined" ? bridge.accentColor : "#0A84FF")
    property bool findBarVisible: false
    property string findQuery: ""
    property bool findCaseSensitive: false
    property int matchCount: 0
    property int currentLine: 1
    property int currentColumn: 1
    property bool syncingFromBridge: false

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

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: rootWindow.isDark ? "#11151C" : "#F5F7FA"
        border.color: rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(0, 0, 0, 0.12)
        border.width: 1
        clip: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ── Top Window Bar & Controls ─────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                color: rootWindow.isDark ? "#161B24" : "#E9EDF2"

                MouseArea {
                    anchors.fill: parent
                    onPressed: rootWindow.startSystemMove()
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 10

                    MacTrafficLights {
                        targetWindow: rootWindow
                    }

                    Text {
                        text: (typeof bridge !== "undefined" ? bridge.activeTitle : "Untitled")
                        color: rootWindow.isDark ? "#F5F5F7" : "#111827"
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
                                       ? (rootWindow.isDark ? Qt.rgba(1,1,1,0.16) : Qt.rgba(0,0,0,0.12))
                                       : (tbBtnMouse.containsMouse
                                          ? (rootWindow.isDark ? Qt.rgba(1,1,1,0.10) : Qt.rgba(0,0,0,0.06))
                                          : "transparent")
                                border.color: rootWindow.isDark ? Qt.rgba(1,1,1,0.08) : Qt.rgba(0,0,0,0.08)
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
                                        color: rootWindow.isDark ? "#E5E7EB" : "#1F2937"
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
                }
            }

            // Hairline separator
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 1
                color: rootWindow.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.08)
            }

            // ── Document Tab Bar ──────────────────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                color: rootWindow.isDark ? "#131822" : "#EDF1F6"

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
                                           ? (rootWindow.isDark ? "#1E2534" : "#FFFFFF")
                                           : (tabMouse.containsMouse
                                              ? (rootWindow.isDark ? Qt.rgba(1,1,1,0.06) : Qt.rgba(0,0,0,0.05))
                                              : "transparent")
                                    border.color: modelData.active
                                                  ? (rootWindow.isDark ? Qt.rgba(1,1,1,0.12) : Qt.rgba(0,0,0,0.10))
                                                  : "transparent"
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
                                            color: modelData.active
                                                   ? (rootWindow.isDark ? "#FFFFFF" : "#111827")
                                                   : (rootWindow.isDark ? "#9CA3AF" : "#4B5563")
                                            font.pixelSize: 12
                                            font.weight: modelData.active ? Font.Medium : Font.Normal
                                            elide: Text.ElideMiddle
                                        }

                                        Text {
                                            text: "×"
                                            font.pixelSize: 13
                                            color: closeTabMouse.containsMouse
                                                   ? (rootWindow.isDark ? "#FFFFFF" : "#111827")
                                                   : (rootWindow.isDark ? "#6B7280" : "#9CA3AF")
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
                        color: addTabMouse.containsMouse
                               ? (rootWindow.isDark ? Qt.rgba(1,1,1,0.10) : Qt.rgba(0,0,0,0.06))
                               : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "+"
                            font.pixelSize: 15
                            color: rootWindow.isDark ? "#D1D5DB" : "#374151"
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
                color: rootWindow.isDark ? "#181E29" : "#FFFFFF"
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
                        color: rootWindow.isDark ? "#0E1218" : "#F3F4F6"
                        border.color: findInput.activeFocus ? rootWindow.accent : (rootWindow.isDark ? Qt.rgba(1,1,1,0.12) : Qt.rgba(0,0,0,0.12))
                        border.width: 1

                        TextInput {
                            id: findInput
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: TextInput.AlignVCenter
                            color: rootWindow.isDark ? "#F3F4F6" : "#111827"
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
                                color: rootWindow.isDark ? "#6B7280" : "#9CA3AF"
                                font.pixelSize: 12
                                visible: !findInput.text
                            }
                        }
                    }

                    Text {
                        text: rootWindow.findQuery ? (rootWindow.matchCount + " matches") : ""
                        color: rootWindow.isDark ? "#9CA3AF" : "#6B7280"
                        font.pixelSize: 11
                    }

                    Button {
                        text: "Prev"
                        flat: true
                        onClicked: rootWindow.runFind(true)
                    }
                    Button {
                        text: "Next"
                        flat: true
                        onClicked: rootWindow.runFind(false)
                    }
                    Button {
                        text: "Aa"
                        checkable: true
                        checked: rootWindow.findCaseSensitive
                        onToggled: {
                            rootWindow.findCaseSensitive = checked
                            if (typeof bridge !== "undefined") {
                                rootWindow.matchCount = bridge.countOccurrences(rootWindow.findQuery, checked)
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: "×"
                        font.pixelSize: 16
                        color: rootWindow.isDark ? "#9CA3AF" : "#6B7280"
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
                color: rootWindow.isDark ? "#0D1117" : "#FFFFFF"

                RowLayout {
                    anchors.fill: parent
                    spacing: 0

                    // Synchronized Line Numbers Gutter
                    Rectangle {
                        Layout.preferredWidth: 52
                        Layout.fillHeight: true
                        color: rootWindow.isDark ? "#11161F" : "#F8FAFC"
                        clip: true

                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: rootWindow.isDark ? Qt.rgba(1,1,1,0.07) : Qt.rgba(0,0,0,0.07)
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
                                           ? (rootWindow.isDark ? "#E5E7EB" : "#111827")
                                           : (rootWindow.isDark ? "#4B5563" : "#9CA3AF")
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
                            color: rootWindow.isDark ? "#E6EDF3" : "#1F2937"
                            selectionColor: Qt.rgba(0.04, 0.52, 1.0, 0.35)
                            selectedTextColor: rootWindow.isDark ? "#FFFFFF" : "#111827"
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
                color: rootWindow.isDark ? "#141923" : "#EDF1F6"

                Rectangle {
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                    height: 1
                    color: rootWindow.isDark ? Qt.rgba(1,1,1,0.07) : Qt.rgba(0,0,0,0.08)
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 14

                    Text {
                        text: typeof bridge !== "undefined" && bridge.activeFilePath ? bridge.activeFilePath : "Unsaved buffer"
                        color: rootWindow.isDark ? "#9CA3AF" : "#6B7280"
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
                        color: rootWindow.isDark ? "#D1D5DB" : "#374151"
                        font.pixelSize: 11
                    }

                    Text {
                        text: "UTF-8  •  " + (typeof bridge !== "undefined" ? bridge.fontSize : 13) + "px"
                        color: rootWindow.isDark ? "#9CA3AF" : "#6B7280"
                        font.pixelSize: 11
                    }
                }
            }
        }
    }
}
