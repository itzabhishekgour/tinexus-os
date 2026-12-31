// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    objectName: "aboutPage"

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property string relVer: (typeof bridge !== "undefined" && bridge.osReleaseVersion) ? bridge.osReleaseVersion : ((typeof bridge !== "undefined" && bridge.appVersion) ? bridge.appVersion : "")
    readonly property string hostName: (typeof bridge !== "undefined" && bridge.deviceHostname) ? bridge.deviceHostname : ""
    readonly property bool hostBusy: (typeof bridge !== "undefined" && bridge.hostnameChanging === true)
    readonly property string osNameStr: (typeof bridge !== "undefined" && bridge.osName) ? bridge.osName : ((typeof bridge !== "undefined" && bridge.osVersion) ? bridge.osVersion : "")
    readonly property string osTypeStr: (typeof bridge !== "undefined" && bridge.osType) ? bridge.osType : ""
    readonly property string osArchStr: (typeof bridge !== "undefined" && bridge.osArch) ? bridge.osArch : ""
    readonly property string kernelStr: (typeof bridge !== "undefined" && bridge.kernelVersion) ? bridge.kernelVersion : ""
    readonly property string windowingStr: (typeof bridge !== "undefined" && bridge.windowingSystem) ? bridge.windowingSystem : ""
    readonly property string virtStr: (typeof bridge !== "undefined" && bridge.virtualization) ? bridge.virtualization : ""
    readonly property string compStr: (typeof bridge !== "undefined" && bridge.compositorInfo && bridge.compositorInfo.length > 0) ? bridge.compositorInfo : ""
    readonly property string modelStr: (typeof bridge !== "undefined" && bridge.hardwareModel) ? bridge.hardwareModel : ""
    readonly property int cpuCoreCount: (typeof bridge !== "undefined" && bridge.cpuCores) ? bridge.cpuCores : 0
    readonly property string cpuRawStr: (typeof bridge !== "undefined" && bridge.cpuModel) ? bridge.cpuModel : ""
    readonly property string cpuTopoStr: (typeof bridge !== "undefined" && bridge.cpuTopologyText) ? bridge.cpuTopologyText : ""
    readonly property string cpuFreqStr: (typeof bridge !== "undefined" && bridge.cpuFrequencyText) ? bridge.cpuFrequencyText : ""
    readonly property string cpuCacheStr: (typeof bridge !== "undefined" && bridge.cpuCacheText) ? bridge.cpuCacheText : ""
    readonly property string cpuIdStr: (typeof bridge !== "undefined" && bridge.cpuSteppingText) ? bridge.cpuSteppingText : ""
    readonly property string cpuUcodeStr: (typeof bridge !== "undefined" && bridge.cpuMicrocodeText) ? bridge.cpuMicrocodeText : ""
    readonly property string cpuStr: cpuRawStr
    readonly property string memStr: (typeof bridge !== "undefined" && bridge.memInfo) ? bridge.memInfo : ""
    readonly property string storStr: (typeof bridge !== "undefined" && bridge.storageInfo) ? bridge.storageInfo : ""
    readonly property string gfxStr: (typeof bridge !== "undefined" && bridge.graphicsEngine) ? bridge.graphicsEngine : ""
    readonly property string dispStr: (typeof bridge !== "undefined" && bridge.displayInfo) ? bridge.displayInfo : ""
    readonly property string updStatus: (typeof bridge !== "undefined" && bridge.updateStatus) ? bridge.updateStatus : qsTr("Ready to check for updates")
    readonly property bool updChecking: (typeof bridge !== "undefined") ? bridge.updateChecking : false
    readonly property bool updInstalling: (typeof bridge !== "undefined") ? bridge.updateInstalling : false
    readonly property int updCount: (typeof bridge !== "undefined") ? bridge.updatesAvailable : 0

    // Drill-down subpage contract read by MainWindow header
    readonly property int subPageDepth: pageStack.depth
    readonly property string subPageTitle: pageStack.currentSubTitle
    function popSubPage() { pageStack.popSubPage() }
    function resetSubPage() { pageStack.resetToRoot() }
    function openSubPage(name) {
        if (name === "device") pageStack.pushSubPage(deviceNameSubPage)
        else if (name === "system") pageStack.pushSubPage(systemSubPage)
        else if (name === "hardware") pageStack.pushSubPage(hardwareSubPage)
    }

    signal requestSystemReport()

    TinexusPageStack {
        id: pageStack
        anchors.fill: parent
        initialItem: aboutRootPage
    }

    // ── Root Overview Page ─────────────────────────────────────────────────
    Component {
        id: aboutRootPage

        ScrollView {
            id: aboutRootScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: ""

            ColumnLayout {
                width: Math.max(300, Math.min(aboutRootScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                // Centered Large Logo + Custom Tinexus OS Wordmark
                Item {
                    Layout.fillWidth: true
                    implicitHeight: heroCol.implicitHeight + 22

                    Column {
                        id: heroCol
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Image {
                            width: 68
                            height: 68
                            sourceSize: Qt.size(136, 136)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            source: "image://tinexus/tinexus-logo"
                            anchors.horizontalCenter: parent.horizontalCenter
                        }

                        Image {
                            width: 176
                            height: 40
                            sourceSize: Qt.size(264, 60)
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            source: root.isDark
                                    ? "image://tinexus/tinexus-wordmark-dark"
                                    : "image://tinexus/tinexus-wordmark-light"
                            anchors.horizontalCenter: parent.horizontalCenter
                            Accessible.name: qsTr("Tinexus OS")
                        }

                        Text {
                            visible: root.relVer.length > 0
                            text: root.relVer
                            textFormat: Text.PlainText
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            anchors.horizontalCenter: parent.horizontalCenter
                        }
                    }
                }

                // Editable Device Name Card (with >)
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: devRowCol.implicitHeight

                    ColumnLayout {
                        id: devRowCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("Device Name")
                            valueText: root.hostName
                            isFirst: true
                            isLast: true
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(deviceNameSubPage)
                        }
                    }
                }

                // System & Hardware Drill-Down Rows
                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: overviewCol.implicitHeight

                    ColumnLayout {
                        id: overviewCol
                        anchors.fill: parent
                        spacing: 0

                        TinexusNavRow {
                            title: qsTr("About This Computer")
                            subtitle: qsTr("Operating system, kernel, windowing, and license")
                            iconName: "dialog-information-symbolic"
                            iconColor: root.acc.primary
                            valueText: root.osNameStr
                            isFirst: true
                            showSeparator: true
                            onClicked: pageStack.pushSubPage(systemSubPage)
                        }

                        TinexusNavRow {
                            title: qsTr("Hardware")
                            subtitle: qsTr("Model, processor, memory, storage, graphics, and display")
                            iconName: "computer-symbolic"
                            iconColor: "#30D158"
                            isLast: true
                            showSeparator: false
                            onClicked: pageStack.pushSubPage(hardwareSubPage)
                        }
                    }
                }

                // Updates & Diagnostics
                Text {
                    text: qsTr("Updates & Diagnostics")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 2
                }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: maintCol.implicitHeight

                    ColumnLayout {
                        id: maintCol
                        anchors.fill: parent
                        spacing: 0

                        Item {
                            id: updRow
                            Layout.fillWidth: true
                            implicitHeight: Math.max(Math.round(58 * Math.max(1.0, Theme.fontScale)), updTextCol.implicitHeight + 24)
                            height: implicitHeight

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12

                                Rectangle {
                                    Layout.preferredWidth: 28
                                    Layout.preferredHeight: 28
                                    radius: 7
                                    Layout.alignment: Qt.AlignVCenter
                                    color: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.16 : 0.12)
                                    border.color: Qt.rgba(root.acc.primary.r, root.acc.primary.g, root.acc.primary.b, root.isDark ? 0.28 : 0.22)
                                    border.width: 1

                                    Image {
                                        anchors.centerIn: parent
                                        width: 15
                                        height: 15
                                        sourceSize: Qt.size(30, 30)
                                        fillMode: Image.PreserveAspectFit
                                        source: "image://tinexus/system-software-update-symbolic?color=" + encodeURIComponent(root.acc.primary)
                                        Accessible.ignored: true
                                    }
                                }

                                ColumnLayout {
                                    id: updTextCol
                                    spacing: 3
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 120
                                    Layout.alignment: Qt.AlignVCenter

                                    Text {
                                        text: qsTr("Software Update")
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    Text {
                                        text: root.updStatus
                                        textFormat: Text.PlainText
                                        color: root.pal.textSecondary
                                        font.pixelSize: Theme.sp(11)
                                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                        Layout.fillWidth: true
                                    }
                                }

                                RowLayout {
                                    spacing: 8
                                    Layout.alignment: Qt.AlignVCenter

                                    TinexusButton {
                                        visible: root.updCount > 0
                                        text: root.updInstalling ? qsTr("Installing...") : qsTr("Install (%1)").arg(root.updCount)
                                        iconName: "system-software-install-symbolic"
                                        primary: true
                                        enabled: !root.updChecking && !root.updInstalling
                                        onClicked: if (typeof bridge !== "undefined") bridge.installUpdates()
                                    }

                                    TinexusButton {
                                        text: root.updChecking ? qsTr("Checking...") : qsTr("Check for Updates")
                                        iconName: "system-software-update-symbolic"
                                        enabled: !root.updChecking && !root.updInstalling
                                        onClicked: if (typeof bridge !== "undefined") bridge.checkForUpdates()
                                    }
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.leftMargin: 56
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.pal.borderSubtle
                            }
                        }

                        TinexusNavRow {
                            title: qsTr("System Report")
                            subtitle: qsTr("Inspect hardware details and running platform services")
                            iconName: "utilities-system-monitor-symbolic"
                            iconColor: root.pal.textSecondary
                            isLast: true
                            showSeparator: false
                            onClicked: root.requestSystemReport()
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 0: Rename Device Name (polkit org.freedesktop.hostname1) ───
    Component {
        id: deviceNameSubPage

        ScrollView {
            id: deviceScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Device Name")

            ColumnLayout {
                width: Math.max(300, Math.min(deviceScroll.availableWidth - 48, 600))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                Item { height: 2 }

                TinexusCard {
                    Layout.fillWidth: true
                    implicitHeight: renameCol.implicitHeight + 32

                    ColumnLayout {
                        id: renameCol
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 10

                        readonly property string draftTrimmed: nameInput.text.trim()
                        readonly property bool isValidDraft: /^[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$/.test(draftTrimmed)
                        readonly property bool isDirty: draftTrimmed.length > 0 && draftTrimmed !== root.hostName

                        Text {
                            text: qsTr("Computer Hostname")
                            color: root.pal.textPrimary
                            font.pixelSize: Theme.sp(13)
                            font.weight: Font.Medium
                        }

                        Text {
                            text: qsTr("Used to identify this computer on your local network. Changing it requires administrator approval.")
                            color: root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            radius: 8
                            color: root.pal.inputBg
                            border.color: nameInput.activeFocus
                                          ? (renameCol.draftTrimmed.length > 0 && !renameCol.isValidDraft ? root.pal.error : root.acc.focus_ring)
                                          : root.pal.borderHairline
                            border.width: nameInput.activeFocus ? 2 : 1

                            TextInput {
                                id: nameInput
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                verticalAlignment: TextInput.AlignVCenter
                                color: root.pal.textPrimary
                                font.pixelSize: Theme.sp(13)
                                selectByMouse: true
                                clip: true
                                maximumLength: 63
                                text: root.hostName
                                enabled: !root.hostBusy
                                Component.onCompleted: {
                                    text = root.hostName
                                    forceActiveFocus()
                                    selectAll()
                                }
                                Keys.onReturnPressed: {
                                    if (renameCol.isValidDraft && renameCol.isDirty && !root.hostBusy && typeof bridge !== "undefined") {
                                        bridge.setDeviceHostname(renameCol.draftTrimmed)
                                    }
                                }
                            }
                        }

                        Text {
                            text: (renameCol.draftTrimmed.length > 0 && !renameCol.isValidDraft)
                                  ? qsTr("Use letters, numbers, or hyphens (-). Cannot start or end with a hyphen.")
                                  : qsTr("Allowed: letters, numbers, and hyphens (-), max 63 characters.")
                            color: (renameCol.draftTrimmed.length > 0 && !renameCol.isValidDraft)
                                   ? root.pal.error
                                   : root.pal.textSecondary
                            font.pixelSize: Theme.sp(11)
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            spacing: 8

                            Item { Layout.fillWidth: true }

                            TinexusButton {
                                text: qsTr("Cancel")
                                onClicked: root.popSubPage()
                            }

                            TinexusButton {
                                text: root.hostBusy ? qsTr("Saving...") : qsTr("Save")
                                primary: true
                                enabled: renameCol.isValidDraft && renameCol.isDirty && !root.hostBusy
                                onClicked: {
                                    if (typeof bridge !== "undefined") {
                                        bridge.setDeviceHostname(renameCol.draftTrimmed)
                                    }
                                }
                            }
                        }
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 1: About This Computer (OS & Kernel separated) ─────────────
    Component {
        id: systemSubPage

        ScrollView {
            id: sysDetailScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("About This Computer")

            ColumnLayout {
                width: Math.max(300, Math.min(sysDetailScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10

                Item { height: 2 }

                Text {
                    text: qsTr("Software & Identity")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    id: sysCard
                    Layout.fillWidth: true
                    implicitHeight: aboutDetailCol.implicitHeight

                    readonly property var softwareRows: {
                        var rows = []
                        if (root.hostName.length > 0)     rows.push({ label: qsTr("Device Name"),       value: root.hostName, copyable: false })
                        if (root.osNameStr.length > 0)    rows.push({ label: qsTr("Operating System"),  value: root.osNameStr, copyable: false })
                        if (root.osTypeStr.length > 0)    rows.push({ label: qsTr("OS Type"),           value: root.osTypeStr, copyable: false })
                        if (root.relVer.length > 0)       rows.push({ label: qsTr("Version & Channel"), value: root.relVer, copyable: true })
                        if (root.kernelStr.length > 0)    rows.push({ label: qsTr("Kernel"),            value: root.kernelStr, copyable: false })
                        if (root.windowingStr.length > 0) rows.push({ label: qsTr("Windowing System"),  value: root.windowingStr, copyable: false })
                        if (root.compStr.length > 0)      rows.push({ label: qsTr("Compositor"),        value: root.compStr, copyable: false })
                        if (root.virtStr.length > 0)      rows.push({ label: qsTr("Virtualization"),    value: root.virtStr, copyable: false })
                        rows.push({ label: qsTr("License"), value: "GPL-2.0-or-later / Apache-2.0", copyable: false })
                        return rows
                    }

                    ColumnLayout {
                        id: aboutDetailCol
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: sysCard.softwareRows

                            delegate: Item {
                                id: swRowItem
                                required property var modelData
                                required property int index
                                property bool justCopied: false

                                Timer {
                                    id: copiedResetTimer
                                    interval: 1500
                                    onTriggered: swRowItem.justCopied = false
                                }

                                Layout.fillWidth: true
                                implicitHeight: Math.max(Math.round(42 * Math.max(1.0, Theme.fontScale)), valCol.implicitHeight + 16)
                                height: implicitHeight

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 16
                                    spacing: 12

                                    Text {
                                        text: swRowItem.modelData.label
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ColumnLayout {
                                        id: valCol
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        Layout.alignment: Qt.AlignVCenter

                                        Text {
                                            text: swRowItem.modelData.value
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(12)
                                            horizontalAlignment: Text.AlignRight
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            Layout.fillWidth: true
                                        }
                                    }

                                    Rectangle {
                                        visible: Boolean(swRowItem.modelData.copyable)
                                        Layout.preferredWidth: 26
                                        Layout.preferredHeight: 26
                                        radius: 6
                                        Layout.alignment: Qt.AlignVCenter
                                        activeFocusOnTab: visible
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("Copy version and build string")
                                        color: copyVerArea.pressed
                                               ? root.pal.pressedFill
                                               : (copyVerArea.containsMouse ? root.pal.hoverFill : "transparent")
                                        border.color: activeFocus ? root.acc.focus_ring : (copyVerArea.containsMouse ? root.pal.borderHairline : "transparent")
                                        border.width: activeFocus ? 2 : 1

                                        function triggerCopy() {
                                            if (typeof bridge !== "undefined") bridge.copyVersionString()
                                            swRowItem.justCopied = true
                                            copiedResetTimer.restart()
                                        }

                                        Keys.onReturnPressed: (event) => { triggerCopy(); event.accepted = true }
                                        Keys.onEnterPressed: (event) => { triggerCopy(); event.accepted = true }
                                        Keys.onSpacePressed: (event) => { triggerCopy(); event.accepted = true }

                                        Image {
                                            anchors.centerIn: parent
                                            width: 13
                                            height: 13
                                            sourceSize: Qt.size(26, 26)
                                            fillMode: Image.PreserveAspectFit
                                            source: "image://tinexus/"
                                                    + (swRowItem.justCopied ? "emblem-ok-symbolic" : "edit-copy-symbolic")
                                                    + "?color=" + encodeURIComponent(swRowItem.justCopied ? root.pal.success : (copyVerArea.containsMouse ? root.pal.textPrimary : root.pal.textSecondary))
                                            Accessible.ignored: true
                                        }

                                        MouseArea {
                                            id: copyVerArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: parent.triggerCopy()
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 16
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: root.pal.borderSubtle
                                    visible: swRowItem.index < sysCard.softwareRows.length - 1
                                }
                            }
                        }
                    }
                }

                // Copy Software Details Button below About This Computer card
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 2

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        text: qsTr("Copy Software Details")
                        iconName: "edit-copy-symbolic"
                        onClicked: if (typeof bridge !== "undefined") bridge.copySoftwareDetails()
                    }
                }

                Item { height: 14 }
            }
        }
    }

    // ── Subpage 2: Hardware Specifications ─────────────────────────────────
    Component {
        id: hardwareSubPage

        ScrollView {
            id: hwDetailScroll
            clip: true
            contentWidth: availableWidth
            readonly property string subTitle: qsTr("Hardware")

            ColumnLayout {
                width: Math.max(300, Math.min(hwDetailScroll.availableWidth - 48, 680))
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10

                Item { height: 2 }

                Text {
                    text: qsTr("Hardware Details")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                }

                TinexusCard {
                    id: hwCard
                    Layout.fillWidth: true
                    implicitHeight: hwDetailCol.implicitHeight

                    readonly property var hardwareRows: {
                        var rows = []
                        if (root.modelStr.length > 0) rows.push({ label: qsTr("Hardware Model"), value: root.modelStr })
                        if (root.memStr.length > 0)   rows.push({ label: qsTr("Memory"),         value: root.memStr })
                        if (root.storStr.length > 0)  rows.push({ label: qsTr("Storage"),        value: root.storStr })
                        if (root.gfxStr.length > 0)   rows.push({ label: qsTr("Graphics"),       value: root.gfxStr })
                        if (root.dispStr.length > 0)  rows.push({ label: qsTr("Display"),        value: root.dispStr })
                        return rows
                    }

                    ColumnLayout {
                        id: hwDetailCol
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: hwCard.hardwareRows

                            delegate: Item {
                                required property var modelData
                                required property int index

                                Layout.fillWidth: true
                                implicitHeight: Math.max(Math.round(42 * Math.max(1.0, Theme.fontScale)), hwValCol.implicitHeight + 16)
                                height: implicitHeight

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 16
                                    spacing: 16

                                    Text {
                                        text: modelData.label
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ColumnLayout {
                                        id: hwValCol
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        Layout.alignment: Qt.AlignVCenter

                                        Text {
                                            text: modelData.value
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(12)
                                            horizontalAlignment: Text.AlignRight
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            Layout.fillWidth: true
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 16
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: root.pal.borderSubtle
                                    visible: index < hwCard.hardwareRows.length - 1
                                }
                            }
                        }
                    }
                }

                // Copy Hardware Details Button right below Display row
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 2

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        text: qsTr("Copy Hardware Details")
                        iconName: "edit-copy-symbolic"
                        onClicked: if (typeof bridge !== "undefined") bridge.copyHardwareDetails()
                    }
                }

                // Separate Processor Section (all fields read dynamically from /proc/cpuinfo & sysfs)
                Text {
                    visible: cpuCard.cpuRows.length > 0
                    text: qsTr("Processor")
                    color: root.pal.textSecondary
                    font.pixelSize: Theme.sp(12)
                    font.weight: Font.DemiBold
                    Layout.leftMargin: 4
                    Layout.topMargin: 6
                }

                TinexusCard {
                    id: cpuCard
                    visible: cpuCard.cpuRows.length > 0
                    Layout.fillWidth: true
                    implicitHeight: cpuDetailCol.implicitHeight

                    readonly property var cpuRows: {
                        var rows = []
                        if (root.cpuRawStr.length > 0)   rows.push({ label: qsTr("Model"),           value: root.cpuRawStr })
                        if (root.cpuTopoStr.length > 0)  rows.push({ label: qsTr("Cores & Threads"), value: root.cpuTopoStr })
                        if (root.osArchStr.length > 0)   rows.push({ label: qsTr("Architecture"),    value: root.osArchStr })
                        if (root.cpuFreqStr.length > 0)  rows.push({ label: qsTr("Clock Speed"),     value: root.cpuFreqStr })
                        if (root.cpuCacheStr.length > 0) rows.push({ label: qsTr("Cache"),           value: root.cpuCacheStr })
                        if (root.cpuIdStr.length > 0)    rows.push({ label: qsTr("Identifier"),      value: root.cpuIdStr })
                        if (root.cpuUcodeStr.length > 0) rows.push({ label: qsTr("Microcode"),       value: root.cpuUcodeStr })
                        return rows
                    }

                    ColumnLayout {
                        id: cpuDetailCol
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: cpuCard.cpuRows

                            delegate: Item {
                                required property var modelData
                                required property int index

                                Layout.fillWidth: true
                                implicitHeight: Math.max(Math.round(42 * Math.max(1.0, Theme.fontScale)), cpuValCol.implicitHeight + 16)
                                height: implicitHeight

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 16
                                    anchors.rightMargin: 16
                                    spacing: 16

                                    Text {
                                        text: modelData.label
                                        color: root.pal.textPrimary
                                        font.pixelSize: Theme.sp(13)
                                        font.weight: Font.Medium
                                        Layout.alignment: Qt.AlignVCenter
                                    }

                                    ColumnLayout {
                                        id: cpuValCol
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 120
                                        Layout.alignment: Qt.AlignVCenter

                                        Text {
                                            text: modelData.value
                                            textFormat: Text.PlainText
                                            color: root.pal.textSecondary
                                            font.pixelSize: Theme.sp(12)
                                            horizontalAlignment: Text.AlignRight
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                            Layout.fillWidth: true
                                        }
                                    }
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 16
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: root.pal.borderSubtle
                                    visible: index < cpuCard.cpuRows.length - 1
                                }
                            }
                        }
                    }
                }

                // Copy Processor Details Button below Processor card
                RowLayout {
                    visible: cpuCard.cpuRows.length > 0
                    Layout.fillWidth: true
                    Layout.topMargin: 2

                    Item { Layout.fillWidth: true }

                    TinexusButton {
                        text: qsTr("Copy Processor Details")
                        iconName: "edit-copy-symbolic"
                        onClicked: if (typeof bridge !== "undefined") bridge.copyProcessorDetails()
                    }
                }

                Item { height: 14 }
            }
        }
    }
}
