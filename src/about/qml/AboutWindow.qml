// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// AboutWindow.qml — Qt6 / QML About Tinexus System Profiler
// 5 Tab Modes: Overview, Displays, Storage, Support, Service
// Authentic Tinexus JellyFluid proportions
// ============================================================================
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import "../../common/qml"

Window {
    id: rootWindow
    width: 720
    height: 480
    minimumWidth: 680
    minimumHeight: 460
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    visibility: Window.Windowed
    title: "About Tinexus"
    onVisibleChanged: if (visible && typeof bridge !== "undefined") bridge.refresh()

    readonly property bool isDark: (typeof bridge !== "undefined") ? bridge.darkMode : true
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    readonly property color accentPrimary: acc.primary
    readonly property color accentHover: acc.hover
    readonly property color accentPressed: acc.pressed
    readonly property color accentBtnText: acc.btn_text

    Timer {
        interval: 3000
        running: rootWindow.visible && rootWindow.activeTab === 0
        repeat: true
        onTriggered: if (typeof bridge !== "undefined") bridge.refresh()
    }

    property int activeTab: 0 // 0: Overview, 1: Displays, 2: Storage, 3: Support, 4: Service

    RoundedWindowFrame {
        cornerRadius: 12
        isSharp: rootWindow.visibility === Window.Maximized || rootWindow.visibility === Window.FullScreen
        fillColor: rootWindow.pal.bgCanvas
        borderColor: rootWindow.pal.borderHairline
        borderWidth: isSharp ? 0 : 1

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ── Top Window Bar & Segmented Tabs ─────────────────────────
        Rectangle {
            Layout.fillWidth: true
            height: 48
            color: rootWindow.isDark ? "#22211E" : rootWindow.pal.bgSidebar
            border.color: rootWindow.pal.borderHairline
            border.width: 1
            z: 10

            // System move drag handler
            MouseArea {
                anchors.fill: parent
                onPressed: rootWindow.startSystemMove()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 12
                spacing: 12

                Text {
                    text: "About Tinexus"
                    color: rootWindow.pal.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    Layout.alignment: Qt.AlignVCenter
                }

                Item { Layout.fillWidth: true }

                // Top Segmented Tab Switcher
                Rectangle {
                    height: 30
                    width: 440
                    radius: 7
                    color: rootWindow.isDark ? Qt.rgba(0, 0, 0, 0.35) : rootWindow.pal.bgCanvas
                    border.color: rootWindow.pal.borderHairline
                    border.width: 1

                    Row {
                        anchors.fill: parent
                        anchors.margins: 2
                        spacing: 2

                        readonly property var tabNames: ["Overview", "Displays", "Storage", "Support", "Service"]

                        Repeater {
                            model: parent.tabNames

                            Rectangle {
                                width: (440 - 4 - 8) / 5
                                height: 26
                                radius: 5
                                color: rootWindow.activeTab === index
                                       ? rootWindow.accentPrimary
                                       : (tabMouse.containsMouse ? rootWindow.pal.hoverFill : "transparent")
                                Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData
                                    color: rootWindow.activeTab === index ? rootWindow.accentBtnText : rootWindow.pal.textSecondary
                                    font.pixelSize: 12
                                    font.bold: rootWindow.activeTab === index
                                }

                                MouseArea {
                                    id: tabMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: rootWindow.activeTab = index
                                }
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                WindowControls {
                    targetWindow: rootWindow
                    isDark: rootWindow.isDark
                    accentIndex: (typeof bridge !== "undefined") ? bridge.accentIndex : 0
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }

        // ── Main Content Area ───────────────────────────────────────
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            RowLayout {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 20

                // ── Left Column: Emblem & Branding ──────────────────
                ColumnLayout {
                    Layout.preferredWidth: 200
                    Layout.fillHeight: true
                    Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                    spacing: 8

                    Item { height: 16 }

                    // Logo Emblem with Ambient Glow
                    Item {
                        Layout.preferredWidth: 104
                        Layout.preferredHeight: 104
                        Layout.alignment: Qt.AlignHCenter

                        // Ambient Glow
                        Rectangle {
                            anchors.centerIn: parent
                            width: 96
                            height: 96
                            radius: 48
                            color: Qt.rgba(rootWindow.accentPrimary.r, rootWindow.accentPrimary.g, rootWindow.accentPrimary.b, rootWindow.isDark ? 0.22 : 0.16)
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: 88
                            height: 88
                            radius: 44
                            color: rootWindow.pal.bgCard
                            border.color: rootWindow.accentPrimary
                            border.width: 2

                            Image {
                                anchors.centerIn: parent
                                width: 56
                                height: 56
                                source: "file:///usr/share/tinexus/tinexus-logo.png"
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                mipmap: true

                                // Fallback if image not staged yet
                                Text {
                                    anchors.centerIn: parent
                                    text: "✦"
                                    color: rootWindow.accentPrimary
                                    font.pixelSize: 32
                                    visible: parent.status !== Image.Ready
                                }
                            }
                        }
                    }

                    Item { height: 8 }

                    Text {
                        text: "Tinexus OS"
                        color: rootWindow.pal.textPrimary
                        font.pixelSize: 18
                        font.bold: true
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Text {
                        text: "Ubuntu Base • JellyFluid DE"
                        color: rootWindow.accentPrimary
                        font.pixelSize: 12
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Text {
                        text: "Version 1.0 (Aura)"
                        color: rootWindow.pal.textSecondary
                        font.pixelSize: 11
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Item { Layout.fillHeight: true }
                }

                // ── Vertical Separator ──────────────────────────────
                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: rootWindow.pal.borderHairline
                }

                // ── Right Column: Tab View Contents ─────────────────
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // 1. OVERVIEW TAB
                    ColumnLayout {
                        anchors.fill: parent
                        visible: rootWindow.activeTab === 0
                        spacing: 12

                        Text {
                            text: typeof bridge !== "undefined" ? bridge.osTitle : "Tinexus OS 1.0 (Aura)"
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 18
                            font.bold: true
                        }

                        Text {
                            text: typeof bridge !== "undefined" ? bridge.osVersion : "Version 1.0 (Aura) • Ubuntu-based Linux (wlroots + Qt 6 JellyFluid)"
                            color: rootWindow.accentPrimary
                            font.pixelSize: 12
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        // Specs Grouped Card
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 196
                            radius: 10
                            color: rootWindow.pal.bgCard
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 0

                                readonly property var specList: [
                                    { label: "Processor",    val: typeof bridge !== "undefined" ? bridge.cpuModel : "Processor" },
                                    { label: "Memory",       val: typeof bridge !== "undefined" ? bridge.memInfo : "RAM" },
                                    { label: "Graphics",     val: typeof bridge !== "undefined" ? bridge.graphicsInfo : "Graphics" },
                                    { label: "Platform",     val: typeof bridge !== "undefined" ? bridge.platformInfo : "Platform" },
                                    { label: "Kernel",       val: typeof bridge !== "undefined" ? bridge.kernelVersion : "Kernel" },
                                    { label: "Root Device",  val: typeof bridge !== "undefined" ? bridge.rootDevice : "Device" }
                                ]

                                Repeater {
                                    model: parent.specList

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 12

                                            Text {
                                                text: modelData.label
                                                color: rootWindow.pal.textSecondary
                                                font.pixelSize: 12
                                                font.bold: true
                                                Layout.preferredWidth: 100
                                            }

                                            Text {
                                                text: modelData.val
                                                color: rootWindow.pal.textPrimary
                                                font.pixelSize: 12
                                                Layout.fillWidth: true
                                                elide: Text.ElideRight
                                            }
                                        }

                                        Rectangle {
                                            Layout.fillWidth: true
                                            height: 1
                                            color: rootWindow.pal.borderSubtle
                                            visible: index < 5
                                        }
                                    }
                                }
                            }
                        }

                        // Action Buttons
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignRight
                            spacing: 12

                            Item { Layout.fillWidth: true }

                            Rectangle {
                                width: 140
                                height: 32
                                radius: 6
                                color: btnReportMouse.pressed ? rootWindow.accentPressed : (btnReportMouse.containsMouse ? rootWindow.accentHover : rootWindow.accentPrimary)
                                border.color: "transparent"
                                border.width: 0

                                Text {
                                    anchors.centerIn: parent
                                    text: "System Report..."
                                    color: rootWindow.accentBtnText
                                    font.pixelSize: 12
                                    font.bold: true
                                }

                                MouseArea {
                                    id: btnReportMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (typeof bridge !== "undefined") bridge.launchSystemReport()
                                }
                            }

                            Rectangle {
                                width: 150
                                height: 32
                                radius: 6
                                color: btnUpdateMouse.pressed ? rootWindow.pal.pressedFill : (btnUpdateMouse.containsMouse ? rootWindow.pal.hoverFill : rootWindow.pal.bgCard)
                                border.color: rootWindow.pal.borderHairline
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    text: "Software Update..."
                                    color: rootWindow.pal.textPrimary
                                    font.pixelSize: 12
                                }

                                MouseArea {
                                    id: btnUpdateMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (typeof bridge !== "undefined") bridge.launchSoftwareUpdate()
                                }
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // 2. DISPLAYS TAB
                    ColumnLayout {
                        anchors.fill: parent
                        visible: rootWindow.activeTab === 1
                        spacing: 14

                        Text {
                            text: "Displays & Graphics"
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 18
                            font.bold: true
                        }

                        Text {
                            text: "High DPI Hardware Accelerated Display Engine"
                            color: rootWindow.accentPrimary
                            font.pixelSize: 12
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        // Display Banner
                        RowLayout {
                            spacing: 16

                            Rectangle {
                                width: 54
                                height: 38
                                radius: 6
                                color: rootWindow.pal.bgCard
                                border.color: rootWindow.accentPrimary
                                border.width: 1.5

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 44
                                    height: 28
                                    color: rootWindow.isDark ? "#131210" : rootWindow.pal.bgSidebar

                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 6
                                        height: 6
                                        radius: 3
                                        color: rootWindow.accentPrimary
                                    }
                                }
                            }

                            ColumnLayout {
                                spacing: 2

                                Text {
                                    text: typeof bridge !== "undefined" ? bridge.displayName : "Built-in Display"
                                    color: rootWindow.pal.textPrimary
                                    font.pixelSize: 14
                                    font.bold: true
                                }

                                Text {
                                    text: "Primary Display • Active Hardware VSync"
                                    color: rootWindow.pal.success
                                    font.pixelSize: 12
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        // Specs Table
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            readonly property var dispList: [
                                { label: "Resolution",    val: typeof bridge !== "undefined" ? bridge.displayResolution : "" },
                                { label: "Refresh Rate",  val: typeof bridge !== "undefined" ? bridge.displayRefreshRate : "" },
                                { label: "UI Scaling",    val: typeof bridge !== "undefined" ? bridge.displayScale : "" },
                                { label: "Color Format",  val: typeof bridge !== "undefined" ? bridge.displayColorFormat : "" },
                                { label: "Render Engine", val: typeof bridge !== "undefined" ? bridge.displayRenderer : "" }
                            ]

                            Repeater {
                                model: parent.dispList

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    Text {
                                        text: modelData.label
                                        color: rootWindow.pal.textSecondary
                                        font.pixelSize: 12
                                        font.bold: true
                                        Layout.preferredWidth: 110
                                    }

                                    Text {
                                        text: modelData.val
                                        color: rootWindow.pal.textPrimary
                                        font.pixelSize: 12
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // 3. STORAGE TAB
                    ColumnLayout {
                        anchors.fill: parent
                        visible: rootWindow.activeTab === 2
                        spacing: 14

                        Text {
                            text: "Storage Management"
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 18
                            font.bold: true
                        }

                        Text {
                            text: typeof bridge !== "undefined" ? 
                                  (Math.round(bridge.storageUsedGb) + " GB used of " + Math.round(bridge.storageTotalGb) + " GB (" + Math.round(bridge.storageUsedPct * 100) + "% allocated)") : ""
                            color: rootWindow.accentPrimary
                            font.pixelSize: 12
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        // Visual Storage Progress Bar
                        Rectangle {
                            Layout.fillWidth: true
                            height: 22
                            radius: 6
                            color: rootWindow.isDark ? "#131210" : rootWindow.pal.bgSidebar
                            border.color: rootWindow.pal.borderHairline
                            border.width: 1
                            clip: true

                            Row {
                                anchors.fill: parent

                                Rectangle {
                                    height: parent.height
                                    width: typeof bridge !== "undefined" ? Math.max(16, parent.width * bridge.storageUsedPct * 0.65) : 80
                                    color: rootWindow.accentPrimary // System & Core
                                }

                                Rectangle {
                                    height: parent.height
                                    width: typeof bridge !== "undefined" ? Math.max(16, parent.width * bridge.storageUsedPct * 0.35) : 40
                                    color: Qt.rgba(rootWindow.accentPrimary.r, rootWindow.accentPrimary.g, rootWindow.accentPrimary.b, 0.52) // Apps & User
                                }
                            }
                        }

                        // Legend
                        RowLayout {
                            spacing: 24

                            Row {
                                spacing: 6
                                Rectangle { width: 10; height: 10; radius: 5; color: rootWindow.accentPrimary; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: "System & Core (Rootfs)"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                            }

                            Row {
                                spacing: 6
                                Rectangle { width: 10; height: 10; radius: 5; color: Qt.rgba(rootWindow.accentPrimary.r, rootWindow.accentPrimary.g, rootWindow.accentPrimary.b, 0.52); anchors.verticalCenter: parent.verticalCenter }
                                Text { text: "Apps & User Space"; color: rootWindow.pal.textPrimary; font.pixelSize: 11 }
                            }

                            Row {
                                spacing: 6
                                Rectangle { width: 10; height: 10; radius: 5; color: rootWindow.pal.borderHairline; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: "Available Free Space"; color: rootWindow.pal.textSecondary; font.pixelSize: 11 }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        // Detail Table
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            readonly property var storList: [
                                { label: "Mount Point", val: typeof bridge !== "undefined" ? bridge.storageMount : "/" },
                                { label: "Device",      val: typeof bridge !== "undefined" ? bridge.storageDevice : "" },
                                { label: "Filesystem",  val: typeof bridge !== "undefined" ? bridge.storageFsType : "" },
                                { label: "Free Space",  val: typeof bridge !== "undefined" ? (Math.round(bridge.storageFreeGb) + " GB Available") : "" }
                            ]

                            Repeater {
                                model: parent.storList

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    Text {
                                        text: modelData.label
                                        color: rootWindow.pal.textSecondary
                                        font.pixelSize: 12
                                        font.bold: true
                                        Layout.preferredWidth: 110
                                    }

                                    Text {
                                        text: modelData.val
                                        color: rootWindow.pal.textPrimary
                                        font.pixelSize: 12
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // 4. SUPPORT TAB
                    ColumnLayout {
                        anchors.fill: parent
                        visible: rootWindow.activeTab === 3
                        spacing: 14

                        Text {
                            text: "Support & Resources"
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 18
                            font.bold: true
                        }

                        Text {
                            text: "Engineering Documentation & Platform Guides"
                            color: rootWindow.accentPrimary
                            font.pixelSize: 12
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            readonly property var supportList: [
                                { title: "Platform Architecture Spec", sub: "docs/03_SYSTEM_ARCHITECTURE.md" },
                                { title: "Wayland Protocols & Layer Shell", sub: "docs/14_WAYLAND_PROTOCOLS.md" },
                                { title: "Performance Guidelines & Budgets", sub: "docs/08_PERFORMANCE.md" },
                                { title: "Source Code Repository", sub: "github.com/itzabhishekgour/TinexusShell" },
                                { title: "Open-Source Licenses", sub: "GNU GPL v2.0 (Core) & Apache 2.0 (SDK)" }
                            ]

                            Repeater {
                                model: parent.supportList

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    Rectangle {
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: rootWindow.accentPrimary
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ColumnLayout {
                                        spacing: 2
                                        Text { text: modelData.title; color: rootWindow.pal.textPrimary; font.pixelSize: 13; font.bold: true }
                                        Text { text: modelData.sub; color: rootWindow.pal.textSecondary; font.pixelSize: 11 }
                                    }
                                }
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // 5. SERVICE TAB
                    ColumnLayout {
                        anchors.fill: parent
                        visible: rootWindow.activeTab === 4
                        spacing: 14

                        Text {
                            text: "Platform Supervision"
                            color: rootWindow.pal.textPrimary
                            font.pixelSize: 18
                            font.bold: true
                        }

                        Text {
                            text: "Supervision Tree & Microservices Status"
                            color: rootWindow.accentPrimary
                            font.pixelSize: 12
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: rootWindow.pal.borderHairline
                        }

                        ScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            ColumnLayout {
                                width: parent.width
                                spacing: 10

                                Repeater {
                                    model: typeof bridge !== "undefined" ? bridge.services : []

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 12

                                        Rectangle {
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: modelData.active ? rootWindow.pal.success : rootWindow.accentPrimary
                                            Layout.alignment: Qt.AlignVCenter
                                        }

                                        ColumnLayout {
                                            Layout.preferredWidth: 160
                                            spacing: 1
                                            Text { text: modelData.name; color: rootWindow.pal.textPrimary; font.pixelSize: 13; font.bold: true }
                                            Text { text: modelData.role; color: rootWindow.pal.textSecondary; font.pixelSize: 11 }
                                        }

                                        Text {
                                            text: modelData.pid
                                            color: rootWindow.pal.textSecondary
                                            font.pixelSize: 12
                                            Layout.preferredWidth: 80
                                        }

                                        Text {
                                            text: modelData.status
                                            color: modelData.active ? rootWindow.pal.success : rootWindow.accentPrimary
                                            font.pixelSize: 11
                                            font.bold: true
                                            Layout.alignment: Qt.AlignRight
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ── Bottom Footer ───────────────────────────────────────────
        Rectangle {
            Layout.fillWidth: true
            height: 28
            color: rootWindow.isDark ? "#131210" : rootWindow.pal.bgSidebar

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: rootWindow.pal.borderHairline
            }

            Text {
                anchors.centerIn: parent
                text: "Tinexus OS (Aura) • Built on Ubuntu (Ubuntu is a trademark of Canonical Ltd.; independent distribution)"
                color: rootWindow.pal.textSecondary
                font.pixelSize: 11
            }
        }
    }
    }
}
