// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// TinexusFileChooser.qml — Shared File & Folder Chooser Component
// Used by Tinexus Text Editor, Photos, Settings wallpaper picker, and the
// org.freedesktop.impl.portal.FileChooser backend (tinexus-portal-chooser).
// Intentionally exposes NO delete, move, rename, or trash actions.
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    property var fcBridge: null
    property bool isDark: fcBridge ? fcBridge.darkMode : true
    property int accentIndex: fcBridge ? fcBridge.accentIndex : 0

    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, accentIndex)
    readonly property color accent: acc.primary
    readonly property color accentBtnText: acc.btn_text
    readonly property string iconTint: encodeURIComponent(pal.textPrimary)

    property bool pathEditActive: false
    property int currentIndex: -1

    function moveSelection(delta) {
        if (!fcBridge || fcBridge.entryCount <= 0) return
        let next = currentIndex + delta
        if (next < 0) next = 0
        if (next >= fcBridge.entryCount) next = fcBridge.entryCount - 1
        currentIndex = next
        fcBridge.selectIndex(next, false)
        if (fcBridge.viewMode === "list") listView.positionViewAtIndex(next, ListView.Contain)
        else gridView.positionViewAtIndex(next, GridView.Contain)
    }

    function openPathEditor() {
        if (!fcBridge) return
        pathEditInput.text = fcBridge.currentDir
        pathEditActive = true
        pathEditInput.forceActiveFocus()
        pathEditInput.selectAll()
    }

    Shortcut {
        sequence: "Ctrl+L"
        context: Qt.WidgetWithChildrenShortcut
        onActivated: root.openPathEditor()
    }
    Shortcut {
        sequence: "Ctrl+H"
        context: Qt.WidgetWithChildrenShortcut
        onActivated: if (root.fcBridge) root.fcBridge.showHidden = !root.fcBridge.showHidden
    }
    Shortcut {
        sequence: "Ctrl+A"
        context: Qt.WidgetWithChildrenShortcut
        onActivated: if (root.fcBridge) root.fcBridge.selectAll()
    }
    Shortcut {
        sequence: "Escape"
        context: Qt.WidgetWithChildrenShortcut
        onActivated: {
            if (!root.fcBridge) return
            if (root.fcBridge.overwriteConfirmOpen) {
                root.fcBridge.cancelOverwrite()
            } else if (root.pathEditActive) {
                root.pathEditActive = false
            } else {
                root.fcBridge.cancel()
            }
        }
    }

    Connections {
        target: root.fcBridge ? root.fcBridge : null
        function onDirectoryChanged() {
            root.currentIndex = (root.fcBridge && root.fcBridge.entryCount > 0) ? 0 : -1
        }
        function onOverwriteConfirmChanged() {
            if (root.fcBridge && root.fcBridge.overwriteConfirmOpen) {
                overwriteCancelBtn.forceActiveFocus()
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: root.pal.bgCanvas

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ── Navigation / Path Toolbar ─────────────────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                color: root.pal.bgSidebar

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 6

                    // Back
                    Rectangle {
                        width: 28; height: 28; radius: 6
                        opacity: (root.fcBridge && root.fcBridge.canGoBack) ? 1.0 : 0.4
                        color: backMa.containsMouse && opacity > 0.5 ? root.pal.hoverFill : "transparent"
                        border.color: root.pal.borderHairline; border.width: 1
                        Image {
                            anchors.centerIn: parent; width: 13; height: 13
                            source: "image://tinexus/go-previous-symbolic?color=" + root.iconTint
                            sourceSize: Qt.size(Math.round(13 * Screen.devicePixelRatio), Math.round(13 * Screen.devicePixelRatio))
                        }
                        MouseArea {
                            id: backMa; anchors.fill: parent; hoverEnabled: true
                            enabled: root.fcBridge && root.fcBridge.canGoBack
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.fcBridge) root.fcBridge.goBack()
                        }
                    }

                    // Up
                    Rectangle {
                        width: 28; height: 28; radius: 6
                        opacity: (root.fcBridge && root.fcBridge.canGoUp) ? 1.0 : 0.4
                        color: upMa.containsMouse && opacity > 0.5 ? root.pal.hoverFill : "transparent"
                        border.color: root.pal.borderHairline; border.width: 1
                        Text { anchors.centerIn: parent; text: "↑"; color: root.pal.textPrimary; font.pixelSize: 13 }
                        MouseArea {
                            id: upMa; anchors.fill: parent; hoverEnabled: true
                            enabled: root.fcBridge && root.fcBridge.canGoUp
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.fcBridge) root.fcBridge.goUp()
                        }
                    }

                    // Path bar (click or Ctrl+L to edit)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        radius: 6
                        color: root.pal.inputBg
                        border.color: pathEditInput.activeFocus ? root.accent : root.pal.borderHairline
                        border.width: 1

                        Text {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: Text.AlignVCenter
                            visible: !root.pathEditActive
                            textFormat: Text.PlainText
                            text: root.fcBridge ? root.fcBridge.currentDir : ""
                            color: root.pal.textPrimary
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.IBeamCursor
                                onClicked: root.openPathEditor()
                            }
                        }

                        TextInput {
                            id: pathEditInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            visible: root.pathEditActive
                            color: root.pal.textPrimary
                            font.pixelSize: 12
                            selectByMouse: true
                            clip: true
                            Keys.onReturnPressed: {
                                if (root.fcBridge) root.fcBridge.navigateTo(text)
                                root.pathEditActive = false
                                contentScope.forceActiveFocus()
                            }
                            Keys.onEnterPressed: {
                                if (root.fcBridge) root.fcBridge.navigateTo(text)
                                root.pathEditActive = false
                                contentScope.forceActiveFocus()
                            }
                            Keys.onEscapePressed: {
                                root.pathEditActive = false
                                contentScope.forceActiveFocus()
                            }
                        }
                    }

                    // Search box
                    Rectangle {
                        Layout.preferredWidth: 150
                        Layout.preferredHeight: 28
                        radius: 6
                        color: root.pal.inputBg
                        border.color: searchInput.activeFocus ? root.accent : root.pal.borderHairline
                        border.width: 1

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.pal.textPrimary
                            font.pixelSize: 12
                            selectByMouse: true
                            clip: true
                            onTextChanged: if (root.fcBridge) root.fcBridge.searchText = text
                            Text {
                                anchors.fill: parent; verticalAlignment: Text.AlignVCenter
                                visible: !searchInput.text
                                text: "Filter..."
                                color: root.pal.textDisabled
                                font.pixelSize: 12
                            }
                        }
                    }

                    // Hidden toggle
                    Rectangle {
                        height: 28; width: 32; radius: 6
                        readonly property bool hiddenOn: root.fcBridge && root.fcBridge.showHidden
                        color: hiddenOn ? root.acc.selected_tint : (hidMa.containsMouse ? root.pal.hoverFill : "transparent")
                        border.color: hiddenOn ? root.accent : root.pal.borderHairline
                        border.width: 1
                        Text { anchors.centerIn: parent; text: ".*"; color: parent.hiddenOn ? root.accent : root.pal.textSecondary; font.pixelSize: 11; font.weight: Font.DemiBold }
                        MouseArea {
                            id: hidMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.fcBridge) root.fcBridge.showHidden = !root.fcBridge.showHidden
                        }
                    }

                    // List / Grid View Switcher
                    Rectangle {
                        height: 28; width: 64; radius: 6
                        color: root.pal.bgCard
                        border.color: root.pal.borderHairline; border.width: 1
                        Row {
                            anchors.centerIn: parent; spacing: 2
                            Rectangle {
                                width: 28; height: 22; radius: 4
                                readonly property bool active: root.fcBridge && root.fcBridge.viewMode === "list"
                                color: active ? root.accent : "transparent"
                                Text { anchors.centerIn: parent; text: "≡"; color: parent.active ? root.accentBtnText : root.pal.textSecondary; font.pixelSize: 13 }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (root.fcBridge) root.fcBridge.viewMode = "list" }
                            }
                            Rectangle {
                                width: 28; height: 22; radius: 4
                                readonly property bool active: root.fcBridge && root.fcBridge.viewMode === "grid"
                                color: active ? root.accent : "transparent"
                                Text { anchors.centerIn: parent; text: "⊞"; color: parent.active ? root.accentBtnText : root.pal.textSecondary; font.pixelSize: 12 }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: if (root.fcBridge) root.fcBridge.viewMode = "grid" }
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.pal.borderHairline }

            // ── Body: Sidebar + File View ─────────────────────────────
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Sidebar Places
                Rectangle {
                    Layout.preferredWidth: 168
                    Layout.fillHeight: true
                    color: root.pal.bgSidebar

                    ListView {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 2
                        model: root.fcBridge ? root.fcBridge.sidebarPlaces : []
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool isCurrent: root.fcBridge && root.fcBridge.currentDir === modelData.path
                            width: ListView.view.width
                            height: 30
                            radius: 6
                            color: isCurrent ? root.acc.selected_tint : (placeMa.containsMouse ? root.pal.hoverFill : "transparent")

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8; anchors.rightMargin: 8
                                spacing: 8
                                Image {
                                    width: 15; height: 15
                                    source: "image://tinexus/" + modelData.icon
                                    sourceSize: Qt.size(Math.round(15 * Screen.devicePixelRatio), Math.round(15 * Screen.devicePixelRatio))
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: modelData.label
                                    color: isCurrent ? root.accent : root.pal.textPrimary
                                    font.pixelSize: 12
                                    font.weight: isCurrent ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: placeMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: if (root.fcBridge) root.fcBridge.navigateTo(modelData.path)
                            }
                        }
                    }
                }

                Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: root.pal.borderHairline }

                // File Area
                Item {
                    id: contentScope
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    focus: true
                    clip: true

                    Keys.onPressed: function(event) {
                        if (!root.fcBridge) return
                        if (event.key === Qt.Key_Down) { root.moveSelection(1); event.accepted = true }
                        else if (event.key === Qt.Key_Up) { root.moveSelection(-1); event.accepted = true }
                        else if (event.key === Qt.Key_Right && root.fcBridge.viewMode === "grid") { root.moveSelection(1); event.accepted = true }
                        else if (event.key === Qt.Key_Left && root.fcBridge.viewMode === "grid") { root.moveSelection(-1); event.accepted = true }
                        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            if (root.currentIndex >= 0) root.fcBridge.activateIndex(root.currentIndex)
                            else root.fcBridge.accept()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Backspace) {
                            root.fcBridge.goUp()
                            event.accepted = true
                        }
                    }

                    // List View
                    ListView {
                        id: listView
                        anchors.fill: parent
                        anchors.margins: 6
                        visible: root.fcBridge && root.fcBridge.viewMode === "list"
                        spacing: 2
                        boundsBehavior: Flickable.StopAtBounds
                        model: root.fcBridge ? root.fcBridge.entryModel : null
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            required property int index
                            required property string name
                            required property string path
                            required property bool isDir
                            required property string sizeText
                            required property string dateText
                            required property string iconName
                            required property bool selected
                            required property bool isReadable

                            width: listView.width - 8
                            height: 30
                            radius: 6
                            opacity: isReadable ? 1.0 : 0.5
                            color: selected
                                   ? root.acc.selected_tint
                                   : (rowMa.containsMouse ? root.pal.hoverFill : "transparent")
                            border.color: selected ? root.accent : "transparent"
                            border.width: selected ? 1 : 0

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8; anchors.rightMargin: 10
                                spacing: 8

                                Image {
                                    width: 18; height: 18
                                    source: "image://tinexus/" + iconName
                                    sourceSize: Qt.size(Math.round(18 * Screen.devicePixelRatio), Math.round(18 * Screen.devicePixelRatio))
                                    fillMode: Image.PreserveAspectFit
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: name
                                    color: root.pal.textPrimary
                                    font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }
                                Text {
                                    Layout.preferredWidth: 72
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    text: sizeText
                                    color: root.pal.textSecondary
                                    font.pixelSize: 11
                                }
                                Text {
                                    Layout.preferredWidth: 92
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    text: dateText
                                    color: root.pal.textSecondary
                                    font.pixelSize: 11
                                }
                            }

                            MouseArea {
                                id: rowMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    contentScope.forceActiveFocus()
                                    root.currentIndex = index
                                    if (root.fcBridge) {
                                        root.fcBridge.selectIndex(index, (mouse.modifiers & Qt.ControlModifier) !== 0)
                                    }
                                }
                                onDoubleClicked: {
                                    if (root.fcBridge) root.fcBridge.activateIndex(index)
                                }
                            }
                        }
                    }

                    // Grid View
                    GridView {
                        id: gridView
                        anchors.fill: parent
                        anchors.margins: 10
                        visible: root.fcBridge && root.fcBridge.viewMode === "grid"
                        cellWidth: 116
                        cellHeight: 104
                        boundsBehavior: Flickable.StopAtBounds
                        model: root.fcBridge ? root.fcBridge.entryModel : null
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            required property int index
                            required property string name
                            required property string path
                            required property bool isDir
                            required property string iconName
                            required property bool selected
                            required property bool isReadable

                            width: 108
                            height: 96
                            radius: 8
                            opacity: isReadable ? 1.0 : 0.5
                            color: selected
                                   ? root.acc.selected_tint
                                   : (gridMa.containsMouse ? root.pal.hoverFill : "transparent")
                            border.color: selected ? root.accent : "transparent"
                            border.width: selected ? 1 : 0

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 8
                                spacing: 4
                                Image {
                                    Layout.alignment: Qt.AlignHCenter
                                    Layout.preferredWidth: 42
                                    Layout.preferredHeight: 42
                                    source: (iconName === "image-x-generic") ? ("file://" + encodeURI(path)) : ("image://tinexus/" + iconName)
                                    sourceSize: Qt.size(96, 96)
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                }
                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignHCenter
                                    textFormat: Text.PlainText
                                    text: name
                                    color: root.pal.textPrimary
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                    maximumLineCount: 2
                                    wrapMode: Text.WrapAnywhere
                                }
                            }

                            MouseArea {
                                id: gridMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: function(mouse) {
                                    contentScope.forceActiveFocus()
                                    root.currentIndex = index
                                    if (root.fcBridge) {
                                        root.fcBridge.selectIndex(index, (mouse.modifiers & Qt.ControlModifier) !== 0)
                                    }
                                }
                                onDoubleClicked: {
                                    if (root.fcBridge) root.fcBridge.activateIndex(index)
                                }
                            }
                        }
                    }

                    // Empty / Error State
                    Text {
                        anchors.centerIn: parent
                        visible: root.fcBridge && root.fcBridge.entryCount === 0
                        textFormat: Text.PlainText
                        text: (root.fcBridge && root.fcBridge.errorText.length > 0)
                              ? root.fcBridge.errorText
                              : "No matching items in this folder."
                        color: (root.fcBridge && root.fcBridge.errorText.length > 0)
                               ? root.pal.error
                               : root.pal.textDisabled
                        font.pixelSize: 12
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: root.pal.borderHairline }

            // ── Save As Filename Row (save mode only) ─────────────────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                visible: root.fcBridge && root.fcBridge.mode === "save"
                color: root.pal.bgSidebar

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14; anchors.rightMargin: 14
                    spacing: 10

                    Text { text: "Name:"; color: root.pal.textSecondary; font.pixelSize: 12 }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        radius: 6
                        color: root.pal.inputBg
                        border.color: saveNameInput.activeFocus ? root.accent : root.pal.borderHairline
                        border.width: 1

                        TextInput {
                            id: saveNameInput
                            anchors.fill: parent
                            anchors.leftMargin: 10; anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.pal.textPrimary
                            font.pixelSize: 12
                            selectByMouse: true
                            clip: true
                            text: root.fcBridge ? root.fcBridge.saveFileName : ""
                            onTextEdited: if (root.fcBridge) root.fcBridge.saveFileName = text
                            Keys.onReturnPressed: if (root.fcBridge) root.fcBridge.accept()
                            Keys.onEnterPressed: if (root.fcBridge) root.fcBridge.accept()
                        }
                    }
                }
            }

            // ── Footer: Filter Dropdown + Error + Cancel / Accept ─────
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 50
                color: root.pal.bgSidebar

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14; anchors.rightMargin: 14
                    spacing: 10

                    ComboBox {
                        id: filterBox
                        visible: root.fcBridge && root.fcBridge.filters.length > 0 && root.fcBridge.mode !== "folder"
                        Layout.preferredWidth: 210
                        Layout.preferredHeight: 30
                        model: root.fcBridge ? root.fcBridge.filters : []
                        textRole: "label"
                        currentIndex: root.fcBridge ? root.fcBridge.activeFilterIndex : 0
                        onActivated: function(idx) {
                            if (root.fcBridge) root.fcBridge.activeFilterIndex = idx
                        }
                        background: Rectangle {
                            radius: 6
                            color: root.pal.inputBg
                            border.color: filterBox.activeFocus ? root.accent : root.pal.borderHairline
                            border.width: 1
                        }
                        contentItem: Text {
                            leftPadding: 10
                            rightPadding: 24
                            textFormat: Text.PlainText
                            text: filterBox.displayText
                            color: root.pal.textPrimary
                            font.pixelSize: 12
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                        indicator: Text {
                            x: filterBox.width - width - 8
                            y: (filterBox.height - height) / 2
                            text: "▾"
                            color: root.pal.textSecondary
                            font.pixelSize: 11
                        }
                        popup: Popup {
                            y: -height - 4
                            width: filterBox.width
                            implicitHeight: contentItem.implicitHeight + 8
                            padding: 4
                            background: Rectangle {
                                radius: 8
                                color: root.pal.bgCard
                                border.color: root.pal.borderHairline
                                border.width: 1
                            }
                            contentItem: ListView {
                                clip: true
                                implicitHeight: contentHeight
                                model: filterBox.popup.visible ? filterBox.delegateModel : null
                                currentIndex: filterBox.highlightedIndex
                            }
                        }
                        delegate: ItemDelegate {
                            width: filterBox.width - 8
                            height: 28
                            highlighted: filterBox.highlightedIndex === index
                            contentItem: Text {
                                textFormat: Text.PlainText
                                text: modelData.label
                                color: root.pal.textPrimary
                                font.pixelSize: 12
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                            }
                            background: Rectangle {
                                radius: 5
                                color: highlighted ? root.acc.selected_tint : "transparent"
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 11
                        color: root.pal.error
                        text: (root.fcBridge && root.fcBridge.errorText.length > 0) ? root.fcBridge.errorText : ""
                    }

                    Rectangle {
                        height: 30; width: 78; radius: 7
                        color: cancelMa.containsMouse ? root.pal.hoverFill : "transparent"
                        border.color: root.pal.borderHairline; border.width: 1
                        Text { anchors.centerIn: parent; text: "Cancel"; color: root.pal.textPrimary; font.pixelSize: 12 }
                        MouseArea {
                            id: cancelMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.fcBridge) root.fcBridge.cancel()
                        }
                    }

                    Rectangle {
                        height: 30; width: Math.max(88, acceptTxt.implicitWidth + 28); radius: 7
                        color: acceptMa.pressed ? Qt.darker(root.accent, 1.1) : root.accent
                        Text {
                            id: acceptTxt
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: root.fcBridge ? root.fcBridge.acceptLabel : "Open"
                            color: root.accentBtnText
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            id: acceptMa; anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root.fcBridge) root.fcBridge.accept()
                        }
                    }
                }
            }
        }
    }

    // ── Save Overwrite Confirmation Modal ─────────────────────────────
    BaseModal {
        open: root.fcBridge ? root.fcBridge.overwriteConfirmOpen : false
        z: 300
        scrimOpacity: 0.48
        cardWidth: 390
        cardHeight: 152
        cardRadius: 12
        onCloseRequested: if (root.fcBridge) root.fcBridge.cancelOverwrite()

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: "Replace existing file?"
                color: root.pal.textPrimary
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.fcBridge ? ("\"" + root.fcBridge.pendingOverwritePath + "\" already exists. Do you want to replace it?") : ""
                color: root.pal.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 2
                elide: Text.ElideMiddle
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }

                Rectangle {
                    id: overwriteCancelBtn
                    activeFocusOnTab: true
                    height: 30; width: 78; radius: 7
                    color: owCancelMa.containsMouse ? root.pal.hoverFill : "transparent"
                    border.color: activeFocus ? root.accent : root.pal.borderHairline
                    border.width: activeFocus ? 2 : 1
                    Keys.onReturnPressed: if (root.fcBridge) root.fcBridge.cancelOverwrite()
                    Keys.onEnterPressed: if (root.fcBridge) root.fcBridge.cancelOverwrite()
                    Text { anchors.centerIn: parent; text: "Cancel"; color: root.pal.textPrimary; font.pixelSize: 12 }
                    MouseArea {
                        id: owCancelMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: if (root.fcBridge) root.fcBridge.cancelOverwrite()
                    }
                }

                Rectangle {
                    id: overwriteReplaceBtn
                    activeFocusOnTab: true
                    height: 30; width: 88; radius: 7
                    color: root.pal.error
                    border.color: activeFocus ? root.accent : "transparent"
                    border.width: activeFocus ? 2 : 0
                    Keys.onReturnPressed: if (root.fcBridge) root.fcBridge.confirmOverwrite()
                    Keys.onEnterPressed: if (root.fcBridge) root.fcBridge.confirmOverwrite()
                    Text { anchors.centerIn: parent; text: "Replace"; color: "#FFFFFF"; font.pixelSize: 12; font.weight: Font.DemiBold }
                    MouseArea {
                        id: owRepMa; anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: if (root.fcBridge) root.fcBridge.confirmOverwrite()
                    }
                }
            }
        }
    }
}
