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
    property var navHistory: [3]
    property int historyIndex: 0
    property bool internalNav: false
    property real navDirection: 1.0
    property bool reportOpen: false
    property real pageTransitionOpacity: 1.0
    property real pageTransitionOffsetX: 0.0
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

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
            from: 0.0
            to: 1.0
            duration: 150
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: window
            property: "pageTransitionOffsetX"
            from: window.navDirection * 14.0
            to: 0.0
            duration: 150
            easing.type: Easing.OutCubic
        }
    }

    Connections {
        target: bridge
        function onCurrentPageChanged() {
            toastBanner.opacity = 0.0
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

            // Left Dual-Layer Sidebar
            Sidebar {
                id: sidebar
                Layout.fillHeight: true
                Layout.preferredWidth: 248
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
                        color: window.pal.bgSidebar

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
                            anchors.rightMargin: 20
                            spacing: 12

                            Row {
                                spacing: 4

                                Rectangle {
                                    width: 24
                                    height: 24
                                    radius: 6
                                    color: backArea.pressed ? window.pal.pressedFill : (backArea.containsMouse ? window.pal.hoverFill : "transparent")
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                    border.color: window.pal.borderHairline
                                    border.width: 1
                                    opacity: window.historyIndex > 0 ? 1.0 : 0.35

                                    Text {
                                        anchors.centerIn: parent
                                        text: "‹"
                                        color: window.pal.textPrimary
                                        font.pixelSize: 16
                                        font.bold: true
                                    }

                                    MouseArea {
                                        id: backArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: window.historyIndex > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: window.goBack()
                                    }
                                }

                                Rectangle {
                                    width: 24
                                    height: 24
                                    radius: 6
                                    color: fwdArea.pressed ? window.pal.pressedFill : (fwdArea.containsMouse ? window.pal.hoverFill : "transparent")
                                    Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                                    border.color: window.pal.borderHairline
                                    border.width: 1
                                    opacity: window.historyIndex < window.navHistory.length - 1 ? 1.0 : 0.35

                                    Text {
                                        anchors.centerIn: parent
                                        text: "›"
                                        color: window.pal.textPrimary
                                        font.pixelSize: 16
                                        font.bold: true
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

                            Row {
                                spacing: 4
                                Text {
                                    text: "Settings"
                                    color: window.pal.textSecondary
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: "›"
                                    color: window.pal.textDisabled
                                    font.pixelSize: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                                Text {
                                    text: window.getPageTitle(bridge.currentPage)
                                    color: window.pal.textPrimary
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                    anchors.verticalCenter: parent.verticalCenter
                                }
                            }

                            Item { Layout.fillWidth: true }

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
                            color: window.pal.borderHairline
                        }
                    }

                    // ── Smooth Transitioning Page Stack ────────────────────
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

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
                        }
                    }
                }
            }
        }
    }

    // ── Wi-Fi Password Modal ───────────────────────────────────────────────
    WifiModal {
        id: wifiModal
        anchors.fill: parent
        z: 200
    }

    // ── System Report Sheet Modal ──────────────────────────────────────────
    Rectangle {
        id: reportModal
        anchors.fill: parent
        opacity: window.reportOpen ? 1.0 : 0.0
        visible: opacity > 0.01 || window.reportOpen
        color: Qt.rgba(0, 0, 0, 0.62)
        z: 98
        Behavior on opacity {
            NumberAnimation {
                duration: window.reportOpen ? 160 : 110
                easing.type: window.reportOpen ? Easing.OutCubic : Easing.InCubic
            }
        }

        MouseArea {
            anchors.fill: parent
            visible: window.reportOpen
            enabled: window.reportOpen
            onClicked: window.reportOpen = false
        }

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 64, 580)
            height: Math.min(parent.height - 64, 420)
            radius: 12
            color: window.pal.bgCard
            border.color: window.pal.borderHairline
            border.width: 1
            scale: window.reportOpen ? 1.0 : 0.96
            Behavior on scale {
                NumberAnimation {
                    duration: window.reportOpen ? 160 : 110
                    easing.type: window.reportOpen ? Easing.OutCubic : Easing.InCubic
                }
            }

            MouseArea { anchors.fill: parent; visible: window.reportOpen; enabled: window.reportOpen }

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
