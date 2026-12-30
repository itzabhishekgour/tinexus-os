// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ApplicationWindow {
    id: window
    visible: true
    visibility: Window.Windowed
    width: 880
    height: 560
    minimumWidth: 740
    minimumHeight: 480
    title: "Tinexus Settings"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint

    // ── Navigation History Tracking ────────────────────────────────────────
    property var navHistory: [0]
    property int historyIndex: 0
    property bool internalNav: false
    property real navDirection: 1.0
    property bool reportOpen: false
    property real pageTransitionOpacity: 1.0
    property real pageTransitionOffsetX: 0.0
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property bool reduceMotion: (typeof bridge !== "undefined" && bridge.reducedMotion === true)
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property var activePageItem: (contentStack.currentIndex >= 0 && contentStack.currentIndex < contentStack.children.length)
                                          ? contentStack.children[contentStack.currentIndex] : null
    readonly property bool inSubPage: (activePageItem && activePageItem.subPageDepth !== undefined && activePageItem.subPageDepth > 1)
    readonly property string activeSubTitle: (inSubPage && activePageItem.subPageTitle !== undefined)
                                             ? String(activePageItem.subPageTitle) : ""
    readonly property bool canGoBack: inSubPage || window.historyIndex > 0

    Component.onCompleted: {
        if (typeof bridge !== "undefined") {
            navHistory = [bridge.currentPage]
            historyIndex = 0
        }
    }

    onClosing: {
        if (typeof bridge !== "undefined" && bridge.wallpaperPickerOpen) {
            bridge.closeWallpaperPicker()
        }
    }

    Binding {
        target: Theme
        property: "fontScale"
        value: (typeof bridge !== "undefined") ? bridge.fontScale : 1.0
    }

    function getPageTitle(pageIndex) {
        switch (pageIndex) {
            case 0: return "Displays"
            case 1: return "Sound"
            case 2: return "Appearance"
            case 3: return "Network"
            case 4: return "Battery & Power"
            case 5: return "Keyboard Shortcuts"
            case 6: return "Privacy & Security"
            case 7: return "About Tinexus"
            case 8: return "Bluetooth"
            case 9: return "Users & Accounts"
            case 10: return "RestInTray"
            case 11: return "Date & Time"
            default: return "Settings"
        }
    }

    function openSystemReport() {
        bridge.refreshSystemReport()
        reportOpen = true
    }

    ParallelAnimation {
        id: pageEnterAnim
        NumberAnimation {
            target: window
            property: "pageTransitionOpacity"
            from: window.reduceMotion ? 1.0 : 0.0
            to: 1.0
            duration: window.reduceMotion ? 0 : 160
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: window
            property: "pageTransitionOffsetX"
            from: window.reduceMotion ? 0.0 : (window.navDirection * 18.0)
            to: 0.0
            duration: window.reduceMotion ? 0 : 160
            easing.type: Easing.OutCubic
        }
    }

    Connections {
        target: bridge
        function onCurrentPageChanged() {
            toastBanner.opacity = 0.0
            for (var i = 0; i < contentStack.children.length; ++i) {
                var child = contentStack.children[i]
                if (child && typeof child.resetSubPage === "function" && i !== bridge.currentPage) {
                    child.resetSubPage()
                }
            }
            if (!internalNav) navDirection = 1.0
            pageEnterAnim.restart()
            if (internalNav) return
            var p = bridge.currentPage
            if (navHistory.length > 0 && navHistory[historyIndex] === p) return
            var newHist = navHistory.slice(0, historyIndex + 1)
            newHist.push(p)
            navHistory = newHist
            historyIndex = navHistory.length - 1
        }
    }

    function goBack() {
        if (window.inSubPage && window.activePageItem && typeof window.activePageItem.popSubPage === "function") {
            window.activePageItem.popSubPage()
            return
        }
        if (historyIndex > 0) {
            historyIndex--
            navDirection = -1.0
            internalNav = true
            bridge.selectPage(navHistory[historyIndex])
            internalNav = false
        }
    }

    function goForward() {
        if (historyIndex < navHistory.length - 1) {
            historyIndex++
            navDirection = 1.0
            internalNav = true
            bridge.selectPage(navHistory[historyIndex])
            internalNav = false
        }
    }

    // ── Keyboard Shortcuts ─────────────────────────────────────────────────
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: !window.reportOpen && !wifiModal.open && !wallpaperPickerModal.open &&
                 (typeof bridge === "undefined" || !bridge.recordingShortcutAction || bridge.recordingShortcutAction.length === 0)
        onActivated: sidebar.focusSearch()
    }

    Shortcut {
        sequences: ["Alt+Left", "Backspace"]
        enabled: window.inSubPage && !window.reportOpen && !wifiModal.open && !wallpaperPickerModal.open &&
                 !(window.activeFocusItem && (window.activeFocusItem.hasOwnProperty("cursorPosition"))) &&
                 (typeof bridge === "undefined" || !bridge.recordingShortcutAction || bridge.recordingShortcutAction.length === 0)
        onActivated: window.goBack()
    }

    Shortcut {
        sequences: [StandardKey.Cancel]
        enabled: window.inSubPage && !window.reportOpen && !wifiModal.open && !wallpaperPickerModal.open &&
                 (typeof bridge === "undefined" || !bridge.recordingShortcutAction || bridge.recordingShortcutAction.length === 0)
        onActivated: window.goBack()
    }

    // ── Main Rounded Window Frame ──────────────────────────────────────────
    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: window.visibility === Window.Maximized || window.visibility === Window.FullScreen
        fillColor: window.pal.bgSidebar
        borderColor: window.pal.borderHairline
        borderWidth: isSharp ? 0 : 1

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Left Sidebar
            Sidebar {
                id: sidebar
                Layout.fillHeight: true
                Layout.preferredWidth: 236
            }

            // Right Content Area
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: window.pal.bgCanvas

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // ── Content Top Header Bar ─────────────────────────────
                    Rectangle {
                        Layout.fillWidth: true
                        height: 48
                        color: window.pal.bgCanvas

                        MouseArea {
                            anchors.fill: parent
                            onPressed: window.startSystemMove()
                            onDoubleClicked: {
                                if (window.visibility === Window.Maximized) {
                                    window.showNormal()
                                } else {
                                    window.showMaximized()
                                }
                            }
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 20
                            anchors.rightMargin: 18
                            spacing: 12

                            Row {
                                spacing: 4

                                Rectangle {
                                    id: backBtn
                                    width: 24
                                    height: 24
                                    radius: 6
                                    activeFocusOnTab: window.canGoBack
                                    Accessible.role: Accessible.Button
                                    Accessible.name: window.inSubPage ? qsTr("Back to %1").arg(window.getPageTitle(typeof bridge !== "undefined" ? bridge.currentPage : 0)) : qsTr("Back")
                                    color: backArea.pressed ? window.pal.pressedFill : (backArea.containsMouse ? window.pal.hoverFill : "transparent")
                                    border.color: backBtn.activeFocus ? window.acc.focus_ring : "transparent"
                                    border.width: backBtn.activeFocus ? 2 : 0
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                    opacity: window.canGoBack ? 1.0 : 0.42

                                    Keys.onReturnPressed: (event) => { window.goBack(); event.accepted = true }
                                    Keys.onEnterPressed: (event) => { window.goBack(); event.accepted = true }
                                    Keys.onSpacePressed: (event) => { window.goBack(); event.accepted = true }

                                    Image {
                                        anchors.centerIn: parent
                                        width: 12
                                        height: 12
                                        sourceSize: Qt.size(12, 12)
                                        source: "image://tinexus/go-previous-symbolic?color=" + encodeURIComponent(window.pal.textPrimary)
                                        fillMode: Image.PreserveAspectFit
                                        Accessible.ignored: true
                                    }

                                    MouseArea {
                                        id: backArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: window.canGoBack ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: window.goBack()
                                    }
                                }

                                Rectangle {
                                    id: fwdBtn
                                    width: 24
                                    height: 24
                                    radius: 6
                                    visible: !window.inSubPage
                                    activeFocusOnTab: !window.inSubPage && window.historyIndex < window.navHistory.length - 1
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Forward")
                                    color: fwdArea.pressed ? window.pal.pressedFill : (fwdArea.containsMouse ? window.pal.hoverFill : "transparent")
                                    border.color: fwdBtn.activeFocus ? window.acc.focus_ring : "transparent"
                                    border.width: fwdBtn.activeFocus ? 2 : 0
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                    opacity: window.historyIndex < window.navHistory.length - 1 ? 1.0 : 0.38

                                    Keys.onReturnPressed: (event) => { window.goForward(); event.accepted = true }
                                    Keys.onEnterPressed: (event) => { window.goForward(); event.accepted = true }
                                    Keys.onSpacePressed: (event) => { window.goForward(); event.accepted = true }

                                    Image {
                                        anchors.centerIn: parent
                                        width: 12
                                        height: 12
                                        sourceSize: Qt.size(12, 12)
                                        source: "image://tinexus/go-next-symbolic?color=" + encodeURIComponent(window.pal.textPrimary)
                                        fillMode: Image.PreserveAspectFit
                                        Accessible.ignored: true
                                    }

                                    MouseArea {
                                        id: fwdArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: window.historyIndex < window.navHistory.length - 1 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: window.goForward()
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignVCenter
                                spacing: 6

                                Text {
                                    id: headerRootTitle
                                    text: window.getPageTitle(typeof bridge !== "undefined" ? bridge.currentPage : 0)
                                    color: window.inSubPage
                                           ? (crumbParentArea.containsMouse ? window.pal.textPrimary : window.pal.textSecondary)
                                           : window.pal.textPrimary
                                    font.pixelSize: Theme.sp(15)
                                    font.weight: window.inSubPage ? Font.Medium : Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.maximumWidth: window.inSubPage ? 190 : 520

                                    MouseArea {
                                        id: crumbParentArea
                                        anchors.fill: parent
                                        enabled: window.inSubPage
                                        hoverEnabled: window.inSubPage
                                        cursorShape: window.inSubPage ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: if (window.inSubPage) window.goBack()
                                    }
                                }

                                Image {
                                    visible: window.inSubPage && window.activeSubTitle.length > 0
                                    Layout.preferredWidth: 11
                                    Layout.preferredHeight: 11
                                    sourceSize: Qt.size(22, 22)
                                    source: "image://tinexus/go-next-symbolic?color=" + encodeURIComponent(window.pal.textSecondary)
                                    fillMode: Image.PreserveAspectFit
                                    opacity: 0.65
                                    Accessible.ignored: true
                                }

                                Text {
                                    visible: window.inSubPage && window.activeSubTitle.length > 0
                                    text: window.activeSubTitle
                                    color: window.pal.textPrimary
                                    font.pixelSize: Theme.sp(15)
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Item {
                                    visible: !window.inSubPage || window.activeSubTitle.length === 0
                                    Layout.fillWidth: true
                                }
                            }

                            WindowControls {
                                targetWindow: window
                                isDark: window.isDark
                                accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: window.pal.borderSubtle
                        }
                    }

                    // ── Smooth Transitioning Page Stack ────────────────────
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.BackButton
                            onClicked: window.goBack()
                            z: 10
                        }

                        StackLayout {
                            id: contentStack
                            anchors.fill: parent
                            currentIndex: bridge.currentPage
                            opacity: window.pageTransitionOpacity
                            transform: Translate { x: window.pageTransitionOffsetX }

                            DisplayPage {}
                            SoundPage {}
                            PersonalizationPage {}
                            NetworkPage {
                                onRequestWifiPassword: (ssid) => wifiModal.openModal(ssid)
                            }
                            SystemPage {}
                            ShortcutsPage {}
                            PrivacyPage {}
                            AboutPage {
                                onRequestSystemReport: window.openSystemReport()
                            }
                            BluetoothPage {}
                            UsersPage {}
                            DockPage {}
                            DateTimePage {}
                        }
                    }
                }
            }
        }
    }

    // ── Wi-Fi Password Modal ───────────────────────────────────────────────
    WifiModal {
        id: wifiModal
        z: 200
    }

    // ── Native Tinexus Wallpaper Picker Modal ──────────────────────────────
    WallpaperPickerModal {
        id: wallpaperPickerModal
        z: 205
    }

    // ── System Report Sheet Modal ──────────────────────────────────────────
    BaseModal {
        id: reportModal
        open: window.reportOpen
        z: 210
        scrimOpacity: 0.62
        cardWidth: Math.min(width - 64, 580)
        cardHeight: Math.min(height - 64, 420)
        cardRadius: 12
        onCloseRequested: window.reportOpen = false

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: "System Diagnostic Report"
                    color: window.pal.textPrimary
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                TinexusButton {
                    text: "Copy Report"
                    primary: true
                    onClicked: bridge.copySystemReport()
                }
                TinexusButton {
                    text: "Close"
                    onClicked: window.reportOpen = false
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 8
                color: window.pal.bgCanvas
                border.color: window.pal.borderHairline
                border.width: 1

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 10
                    TextArea {
                        text: bridge.systemReportText
                        readOnly: true
                        color: window.pal.textPrimary
                        font.family: "JetBrains Mono"
                        font.pixelSize: 11
                        background: null
                    }
                }
            }
        }
    }

    // ── Toast Notification Banner ──────────────────────────────────────────
    Rectangle {
        id: toastBanner
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.margins: 24
        width: Math.min(420, toastText.implicitWidth + 36)
        height: 40
        radius: 8
        color: toastBanner.isError ? window.pal.error : window.pal.bgCard
        border.color: toastBanner.isError ? window.pal.error : window.pal.borderHairline
        border.width: 1
        opacity: 0.0
        z: 100

        property bool isError: false

        Behavior on opacity {
            NumberAnimation { duration: 180 }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 10

            Text {
                id: toastText
                color: toastBanner.isError ? "#FFFFFF" : window.pal.textPrimary
                font.pixelSize: 12
                font.weight: Font.Medium
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
        }

        Timer {
            id: toastTimer
            interval: 3000
            onTriggered: toastBanner.opacity = 0.0
        }
    }

    Connections {
        target: bridge
        function onToastNotification(message, isError) {
            toastText.text = message
            toastBanner.isError = isError
            toastBanner.opacity = 1.0
            toastTimer.restart()
        }
        function onRequestWifiModal(ssid) {
            wifiModal.openModal(ssid)
        }
        function onDismissWifiModal() {
            wifiModal.closeModal()
        }
    }
}
