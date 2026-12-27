// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ApplicationWindow {
    id: rootWindow
    visible: true
    readonly property bool isSci: typeof bridge !== "undefined" && bridge.scientificMode
    readonly property bool isHistoryOpen: typeof bridge !== "undefined" && bridge.historyOpen
    property bool _prevSci: false
    property bool _prevTape: false
    property bool _ready: false
    width: 400
    height: 530
    minimumWidth: (isSci ? 560 : 384) + (isHistoryOpen ? 236 : 0)
    minimumHeight: 480
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: "Tinexus Calculator"

    function syncWidthForModeChange() {
        const sciDelta = (isSci === _prevSci) ? 0 : (isSci ? 196 : -196)
        const tapeDelta = (isHistoryOpen === _prevTape) ? 0 : (isHistoryOpen ? 236 : -236)
        _prevSci = isSci
        _prevTape = isHistoryOpen
        if (!_ready) return
        // Never fight the compositor while maximized or fullscreen
        if (visibility !== Window.Windowed) return
        const nextW = width + sciDelta + tapeDelta
        width = Math.max(minimumWidth, nextW)
    }

    onIsSciChanged: syncWidthForModeChange()
    onIsHistoryOpenChanged: syncWidthForModeChange()
    Component.onCompleted: {
        _prevSci = isSci
        _prevTape = isHistoryOpen
        _ready = true
        if (visibility === Window.Windowed && width < minimumWidth) {
            width = minimumWidth
        }
    }

    readonly property bool isDark: (typeof bridge === "undefined" || bridge.darkMode)
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accent: acc.primary
    readonly property color accentBtnText: acc.btn_text

    component CalcKey: Rectangle {
        id: keyRect
        property string label: ""
        property string token: ""
        property string kind: "num" // num | op | fn | eq | ac
        property string actionName: ""

        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: 9

        readonly property color baseFill: {
            if (kind === "eq") return rootWindow.acc.primary
            if (kind === "op") return rootWindow.acc.selected_tint
            if (kind === "ac") return Qt.rgba(rootWindow.pal.error.r, rootWindow.pal.error.g, rootWindow.pal.error.b, 0.16)
            if (kind === "fn") return rootWindow.isDark ? "#252420" : rootWindow.pal.bgSidebar
            return rootWindow.pal.bgCard
        }

        color: keyMouse.pressed
            ? rootWindow.pal.pressedFill
            : (keyMouse.containsMouse
                ? (kind === "eq" ? rootWindow.acc.hover : rootWindow.pal.hoverFill)
                : baseFill)
        border.color: (kind === "eq" || kind === "op") ? rootWindow.acc.primary : rootWindow.pal.borderHairline
        border.width: 1
        scale: keyMouse.pressed ? 0.96 : 1.0
        Behavior on scale { NumberAnimation { duration: 75 } }

        Text {
            anchors.centerIn: parent
            text: keyRect.label
            color: {
                if (keyRect.kind === "eq") return rootWindow.accentBtnText
                if (keyRect.kind === "op") return rootWindow.acc.primary
                if (keyRect.kind === "ac") return rootWindow.pal.error
                if (keyRect.kind === "fn") return rootWindow.pal.textSecondary
                return rootWindow.pal.textPrimary
            }
            font.family: "Inter"
            font.pixelSize: keyRect.kind === "fn" ? 13 : 17
            font.weight: (keyRect.kind === "eq" || keyRect.kind === "op") ? Font.DemiBold : Font.Medium
            font.features: ({ "tnum": 1 })
        }

        MouseArea {
            id: keyMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                keyScope.forceActiveFocus()
                if (typeof bridge === "undefined") return
                if (keyRect.actionName === "ac") bridge.clearAll()
                else if (keyRect.actionName === "bksp") bridge.backspace()
                else if (keyRect.actionName === "sign") bridge.toggleSign()
                else if (keyRect.actionName === "eval") bridge.evaluate()
                else bridge.appendToken(keyRect.token.length > 0 ? keyRect.token : keyRect.label)
            }
        }
    }

    Shortcut { sequence: "Ctrl+C"; onActivated: if (typeof bridge !== "undefined") bridge.copyResult() }
    Shortcut { sequence: "Ctrl+V"; onActivated: if (typeof bridge !== "undefined") bridge.pasteFromClipboard() }
    Shortcut { sequence: "Ctrl+M"; onActivated: if (typeof bridge !== "undefined") bridge.toggleScientificMode() }

    Item {
        id: keyScope
        anchors.fill: parent
        focus: true
        Component.onCompleted: forceActiveFocus()

        Keys.onPressed: (event) => {
            if (typeof bridge === "undefined") return
            if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return

            switch (event.key) {
            case Qt.Key_Return:
            case Qt.Key_Enter:
            case Qt.Key_Equal:
                bridge.evaluate()
                event.accepted = true
                return
            case Qt.Key_Backspace:
                bridge.backspace()
                event.accepted = true
                return
            case Qt.Key_Escape:
            case Qt.Key_Delete:
                bridge.clearAll()
                event.accepted = true
                return
            case Qt.Key_ParenLeft:
                bridge.appendToken("(")
                event.accepted = true
                return
            case Qt.Key_ParenRight:
                bridge.appendToken(")")
                event.accepted = true
                return
            case Qt.Key_Percent:
                bridge.appendToken("%")
                event.accepted = true
                return
            case Qt.Key_AsciiCircum:
                bridge.appendToken("^")
                event.accepted = true
                return
            case Qt.Key_Exclam:
                bridge.appendToken("!")
                event.accepted = true
                return
            case Qt.Key_Plus:
                bridge.appendToken("+")
                event.accepted = true
                return
            case Qt.Key_Minus:
                bridge.appendToken("-")
                event.accepted = true
                return
            case Qt.Key_Asterisk:
                bridge.appendToken("×")
                event.accepted = true
                return
            case Qt.Key_Slash:
                bridge.appendToken("÷")
                event.accepted = true
                return
            case Qt.Key_Period:
            case Qt.Key_Comma:
                bridge.appendToken(".")
                event.accepted = true
                return
            default:
                if (event.key >= Qt.Key_0 && event.key <= Qt.Key_9) {
                    bridge.appendToken(String(event.key - Qt.Key_0))
                    event.accepted = true
                }
                return
            }
        }

        RoundedWindowFrame {
            cornerRadius: 12
            isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
            fillColor: rootWindow.pal.bgCanvas
            borderColor: rootWindow.pal.borderHairline
            borderWidth: isSharp ? 0 : 1

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // ── Top Window Bar & Mode Controls ───────────────────────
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
                        anchors.leftMargin: 12
                        anchors.rightMargin: 14
                        spacing: 6

                        Image {
                            Layout.preferredWidth: 18
                            Layout.preferredHeight: 18
                            fillMode: Image.PreserveAspectFit
                            source: "image://tinexus/tinexus-calc"
                            sourceSize: Qt.size(Math.round(18 * Screen.devicePixelRatio), Math.round(18 * Screen.devicePixelRatio))
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: "Calculator"
                            color: rootWindow.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        // Standard / Scientific Switcher
                        Rectangle {
                            Layout.preferredHeight: 24
                            Layout.preferredWidth: modeRow.implicitWidth + 8
                            Layout.minimumWidth: modeRow.implicitWidth + 8
                            radius: 7
                            color: rootWindow.pal.bgCard
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            Row {
                                id: modeRow
                                anchors.centerIn: parent
                                spacing: 2

                                Repeater {
                                    model: [
                                        { label: "Std", sci: false },
                                        { label: "Sci", sci: true }
                                    ]
                                    delegate: Rectangle {
                                        width: modeTxt.implicitWidth + 12
                                        height: 18
                                        radius: 5
                                        readonly property bool active: rootWindow.isSci === modelData.sci
                                        color: active ? rootWindow.acc.primary : "transparent"

                                        Text {
                                            id: modeTxt
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: active ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                        }

                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (typeof bridge !== "undefined" && bridge.scientificMode !== modelData.sci) {
                                                    bridge.toggleScientificMode()
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // DEG / RAD Pill (Scientific Mode)
                        Rectangle {
                            visible: rootWindow.isSci
                            Layout.preferredHeight: 22
                            Layout.preferredWidth: degTxt.implicitWidth + 12
                            Layout.minimumWidth: degTxt.implicitWidth + 12
                            radius: 6
                            color: rootWindow.acc.selected_tint
                            border.color: rootWindow.acc.primary
                            border.width: 1

                            Text {
                                id: degTxt
                                anchors.centerIn: parent
                                text: (typeof bridge !== "undefined" && bridge.degreesMode) ? "DEG" : "RAD"
                                color: rootWindow.acc.primary
                                font.family: "Inter"
                                font.pixelSize: 10
                                font.weight: Font.Bold
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (typeof bridge !== "undefined") bridge.toggleDegreesMode()
                            }
                        }

                        // History Drawer Toggle
                        Rectangle {
                            Layout.preferredHeight: 24
                            Layout.preferredWidth: histBtnTxt.implicitWidth + 14
                            Layout.minimumWidth: histBtnTxt.implicitWidth + 14
                            radius: 6
                            color: rootWindow.isHistoryOpen
                                ? rootWindow.acc.selected_tint
                                : (histMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                            border.color: rootWindow.isHistoryOpen ? rootWindow.acc.primary : rootWindow.pal.borderHairline
                            border.width: 1

                            Text {
                                id: histBtnTxt
                                anchors.centerIn: parent
                                text: "Tape"
                                color: rootWindow.isHistoryOpen ? rootWindow.acc.primary : rootWindow.pal.textPrimary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Medium
                            }

                            MouseArea {
                                id: histMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (typeof bridge !== "undefined") {
                                        bridge.historyOpen = !bridge.historyOpen
                                    }
                                }
                            }
                        }

                        // About Button
                        Rectangle {
                            Layout.preferredHeight: 24
                            Layout.preferredWidth: 24
                            Layout.minimumWidth: 24
                            radius: 6
                            color: aboutBtnMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1
                            Text {
                                anchors.centerIn: parent
                                text: "i"
                                color: rootWindow.pal.textSecondary
                                font.family: "Inter"
                                font.pixelSize: 11
                                font.weight: Font.Bold
                            }
                            MouseArea {
                                id: aboutBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: calcAboutWin.present()
                            }
                        }

                        WindowControls {
                            objectName: "calcWindowControls"
                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                            Layout.preferredWidth: implicitWidth
                            Layout.minimumWidth: implicitWidth
                            Layout.rightMargin: 2
                            targetWindow: rootWindow
                            isDark: rootWindow.isDark
                            accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                            Layout.leftMargin: 2
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: rootWindow.pal.borderHairline
                }

                // ── Main Content: Calculator + Optional History Tape ────
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    // Left: Display + Keypad
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.margins: 12
                        spacing: 10

                        // Display Card
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 112
                            radius: 10
                            color: rootWindow.pal.bgCard
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    // 1-Click Copy Result Button
                                    Rectangle {
                                        height: 22
                                        width: copyTxt.implicitWidth + 14
                                        radius: 6
                                        readonly property bool copied: typeof bridge !== "undefined" && bridge.copiedFeedback
                                        color: copied
                                            ? rootWindow.acc.selected_tint
                                            : (copyMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                        border.color: copied ? rootWindow.acc.primary : rootWindow.pal.borderHairline
                                        border.width: 1

                                        Text {
                                            id: copyTxt
                                            anchors.centerIn: parent
                                            text: parent.copied ? "Copied!" : "Copy"
                                            color: parent.copied ? rootWindow.acc.primary : rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 10
                                            font.weight: Font.Medium
                                        }

                                        MouseArea {
                                            id: copyMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: if (typeof bridge !== "undefined") bridge.copyResult()
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        horizontalAlignment: Text.AlignRight
                                        textFormat: Text.PlainText
                                        text: typeof bridge !== "undefined" ? bridge.expression : ""
                                        color: rootWindow.pal.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 13
                                        font.features: ({ "tnum": 1 })
                                        elide: Text.ElideLeft
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    textFormat: Text.PlainText
                                    text: typeof bridge !== "undefined" ? bridge.result : "0"
                                    color: (typeof bridge !== "undefined" && bridge.errorText.length > 0)
                                        ? rootWindow.pal.error
                                        : rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 32
                                    font.weight: Font.Bold
                                    font.features: ({ "tnum": 1 })
                                    fontSizeMode: Text.HorizontalFit
                                    minimumPixelSize: 16
                                    elide: Text.ElideLeft
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    readonly property string subMsg: {
                                        if (typeof bridge === "undefined") return ""
                                        if (bridge.errorText.length > 0) return bridge.errorText
                                        if (bridge.preview.length > 0) return "= " + bridge.preview
                                        return ""
                                    }
                                    text: subMsg
                                    color: (typeof bridge !== "undefined" && bridge.errorText.length > 0)
                                        ? rootWindow.pal.error
                                        : rootWindow.acc.primary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.features: ({ "tnum": 1 })
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        // Memory & CE Row
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            Layout.preferredHeight: 28
                            Layout.maximumHeight: 28
                            spacing: 6

                            Repeater {
                                model: [
                                    { label: "MC", act: "mc" },
                                    { label: "MR", act: "mr" },
                                    { label: "MS", act: "ms" },
                                    { label: "M+", act: "mplus" },
                                    { label: "M−", act: "mminus" },
                                    { label: "CE", act: "ce" }
                                ]
                                delegate: Rectangle {
                                    readonly property bool memLit: (modelData.act === "mc" || modelData.act === "mr") && typeof bridge !== "undefined" && bridge.hasMemory
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    radius: 6
                                    color: memKeyMa.pressed
                                           ? rootWindow.pal.pressedFill
                                           : (memLit ? rootWindow.acc.selected_tint : (memKeyMa.containsMouse ? rootWindow.pal.hoverFill : rootWindow.pal.bgCard))
                                    border.color: memLit ? rootWindow.acc.primary : rootWindow.pal.borderHairline
                                    border.width: 1

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: memLit ? rootWindow.acc.primary : rootWindow.pal.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                    }

                                    MouseArea {
                                        id: memKeyMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (typeof bridge === "undefined") return
                                            if (modelData.act === "mc") bridge.memoryClear()
                                            else if (modelData.act === "mr") bridge.memoryRecall()
                                            else if (modelData.act === "ms") bridge.memoryStore()
                                            else if (modelData.act === "mplus") bridge.memoryAdd()
                                            else if (modelData.act === "mminus") bridge.memorySubtract()
                                            else if (modelData.act === "ce") bridge.clearEntry()
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 8

                            // Scientific Keypad Panel (3 columns x 5 rows)
                            GridLayout {
                                visible: rootWindow.isSci
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 195
                                columns: 3
                                columnSpacing: 6
                                rowSpacing: 6

                                CalcKey { label: "sin";  token: "sin(";  kind: "fn" }
                                CalcKey { label: "cos";  token: "cos(";  kind: "fn" }
                                CalcKey { label: "tan";  token: "tan(";  kind: "fn" }

                                CalcKey { label: "ln";   token: "ln(";   kind: "fn" }
                                CalcKey { label: "log";  token: "log(";  kind: "fn" }
                                CalcKey { label: "√";    token: "sqrt("; kind: "fn" }

                                CalcKey { label: "x²";   token: "^2";    kind: "fn" }
                                CalcKey { label: "xʸ";   token: "^";     kind: "fn" }
                                CalcKey { label: "n!";   token: "!";     kind: "fn" }

                                CalcKey { label: "(";    token: "(";     kind: "fn" }
                                CalcKey { label: ")";    token: ")";     kind: "fn" }
                                CalcKey { label: "1/x";  token: "inv(";  kind: "fn" }

                                CalcKey { label: "π";    token: "π";     kind: "fn" }
                                CalcKey { label: "e";    token: "e";     kind: "fn" }
                                CalcKey { label: "|x|";  token: "abs(";  kind: "fn" }
                            }

                            // Standard Keypad Panel (4 columns x 5 rows)
                            GridLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 320
                                columns: 4
                                columnSpacing: 6
                                rowSpacing: 6

                                CalcKey { label: "AC"; actionName: "ac";   kind: "ac" }
                                CalcKey { label: "⌫";  actionName: "bksp"; kind: "fn" }
                                CalcKey { label: "%";  token: "%";         kind: "fn" }
                                CalcKey { label: "÷";  token: "÷";         kind: "op" }

                                CalcKey { label: "7";  token: "7" }
                                CalcKey { label: "8";  token: "8" }
                                CalcKey { label: "9";  token: "9" }
                                CalcKey { label: "×";  token: "×";         kind: "op" }

                                CalcKey { label: "4";  token: "4" }
                                CalcKey { label: "5";  token: "5" }
                                CalcKey { label: "6";  token: "6" }
                                CalcKey { label: "−";  token: "-";         kind: "op" }

                                CalcKey { label: "1";  token: "1" }
                                CalcKey { label: "2";  token: "2" }
                                CalcKey { label: "3";  token: "3" }
                                CalcKey { label: "+";  token: "+";         kind: "op" }

                                CalcKey { label: "±";  actionName: "sign"; kind: "fn" }
                                CalcKey { label: "0";  token: "0" }
                                CalcKey { label: ".";  token: "." }
                                CalcKey { label: "=";  actionName: "eval"; kind: "eq" }
                            }
                        }
                    }

                    // Right: Slide-Out Calculation History Tape
                    Rectangle {
                        visible: rootWindow.isHistoryOpen
                        Layout.preferredWidth: 236
                        Layout.fillHeight: true
                        color: rootWindow.pal.bgSidebar

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: rootWindow.pal.borderHairline
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: "History Tape"
                                    color: rootWindow.pal.textPrimary
                                    font.family: "Inter"
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    Layout.fillWidth: true
                                }
                                Rectangle {
                                    visible: typeof bridge !== "undefined" && bridge.history.length > 0
                                    width: clearTapeLbl.implicitWidth + 12
                                    height: 20
                                    radius: 5
                                    color: clearTapeMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent"
                                    Text {
                                        id: clearTapeLbl
                                        anchors.centerIn: parent
                                        text: "Clear"
                                        color: clearTapeMouse.containsMouse ? rootWindow.pal.error : rootWindow.pal.textSecondary
                                        font.family: "Inter"
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                    }
                                    MouseArea {
                                        id: clearTapeMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: if (typeof bridge !== "undefined") bridge.clearHistory()
                                    }
                                }
                            }

                            ListView {
                                id: histList
                                visible: typeof bridge !== "undefined" && bridge.history.length > 0
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                spacing: 6
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                model: typeof bridge !== "undefined" ? bridge.history : []

                                delegate: Rectangle {
                                    width: histList.width
                                    height: 50
                                    radius: 8
                                    color: histRowMouse.containsMouse ? rootWindow.pal.hoverFill : rootWindow.pal.bgCard
                                    border.color: rootWindow.pal.borderHairline
                                    border.width: 1

                                    ColumnLayout {
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 2
                                        Text {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignRight
                                            text: modelData.expr || ""
                                            color: rootWindow.pal.textSecondary
                                            font.family: "Inter"
                                            font.pixelSize: 10
                                            elide: Text.ElideLeft
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            horizontalAlignment: Text.AlignRight
                                            text: "= " + (modelData.result || "")
                                            color: rootWindow.pal.textPrimary
                                            font.family: "Inter"
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            font.features: ({ "tnum": 1 })
                                            elide: Text.ElideLeft
                                        }
                                    }

                                    MouseArea {
                                        id: histRowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: if (typeof bridge !== "undefined") bridge.useHistoryEntry(index)
                                    }
                                }
                            }

                            Text {
                                visible: typeof bridge === "undefined" || bridge.history.length === 0
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                wrapMode: Text.WordWrap
                                text: "No calculations yet.\nPress = or Enter to record results."
                                color: rootWindow.pal.textDisabled
                                font.family: "Inter"
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }

            WindowResizeEdges {
                targetWindow: rootWindow
                edgeSize: 5
            }
        }
    }

    TinexusAboutWindow {
        id: calcAboutWin
        appWin: rootWindow
        appName: "Tinexus Calculator"
        appIcon: "tinexus-calc"
        appVersion: (typeof bridge !== "undefined" && bridge) ? bridge.appVersion : "0.1.0"
        appDescription: "Standard and scientific calculator for Tinexus OS."
        appLicense: "GPL-2.0-or-later"
        isDark: rootWindow.isDark
        accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
        whatsNewGroups: (typeof bridge !== "undefined" && bridge && bridge.whatsNewEntries) ? bridge.whatsNewEntries : []
    }
}
