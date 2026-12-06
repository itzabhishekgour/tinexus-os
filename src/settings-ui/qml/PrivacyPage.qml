// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../common/qml"

ScrollView {
    id: root
    objectName: "privacyPage"
    clip: true
    contentWidth: availableWidth

    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    readonly property bool hasRootKey: (typeof bridge !== "undefined") ? bridge.rootKeyPresent : false
    readonly property int auditedCount: (typeof bridge !== "undefined") ? bridge.auditedAppsCount : 0
    readonly property int unverifiedCount: (typeof bridge !== "undefined") ? bridge.unverifiedAppsCount : 0
    readonly property int overridesCount: (typeof bridge !== "undefined") ? bridge.trustedOverridesCount : 0
    readonly property var unverifiedList: (typeof bridge !== "undefined" && bridge.unverifiedApps) ? bridge.unverifiedApps : []

    ColumnLayout {
        id: pageColumn
        width: Math.max(300, Math.min(root.availableWidth - 48, 680))
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10

        Item { height: 2 }

        // ── Status Summary Card ────────────────────────────────────────────
        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: statusRow.implicitHeight + 24

            RowLayout {
                id: statusRow
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                readonly property color stColor: root.unverifiedCount > 0 ? root.pal.warning : root.pal.success

                Rectangle {
                    width: 38
                    height: 38
                    radius: 10
                    color: Qt.rgba(statusRow.stColor.r, statusRow.stColor.g, statusRow.stColor.b, root.isDark ? 0.16 : 0.12)
                    border.color: Qt.rgba(statusRow.stColor.r, statusRow.stColor.g, statusRow.stColor.b, 0.35)
                    border.width: 1

                    Image {
                        width: 20
                        height: 20
                        anchors.centerIn: parent
                        sourceSize: Qt.size(20, 20)
                        fillMode: Image.PreserveAspectFit
                        source: "image://tinexus/"
                                + (root.unverifiedCount > 0 ? "dialog-warning-symbolic" : "emblem-ok-symbolic")
                                + "?color=" + encodeURIComponent(statusRow.stColor)
                    }
                }

                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true
                    Layout.minimumWidth: 130

                    Text {
                        text: root.unverifiedCount > 0
                              ? (root.unverifiedCount + " Unverified App" + (root.unverifiedCount === 1 ? "" : "s") + " Found")
                              : "All Audited Apps Verified"
                        color: root.pal.textPrimary
                        font.pixelSize: Theme.sp(14)
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: root.auditedCount > 0
                              ? (root.auditedCount + " binary checked in /opt/tinexus-apps")
                              : "No third-party binaries in /opt/tinexus-apps"
                        color: root.pal.textSecondary
                        font.pixelSize: Theme.sp(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                TinexusButton {
                    text: "Rescan Apps"
                    iconName: "view-refresh-symbolic"
                    onClicked: if (typeof bridge !== "undefined") bridge.refreshUnverifiedApps()
                }
            }
        }

        // ── Section 1: Application Verification ────────────────────────────
        Text {
            text: "Application Verification"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            Layout.fillWidth: true
            implicitHeight: guardCol.implicitHeight

            ColumnLayout {
                id: guardCol
                anchors.fill: parent
                spacing: 0

                TinexusSettingRow {
                    title: "Platform Signing Key"
                    subtitle: "Ed25519 root key (/etc/tinexus/keys/root.pub)"
                    showSeparator: true

                    Rectangle {
                        height: 22
                        width: keyStateText.implicitWidth + 14
                        radius: 11
                        readonly property color stCol: root.hasRootKey ? root.pal.success : root.pal.textSecondary
                        color: Qt.rgba(stCol.r, stCol.g, stCol.b, root.isDark ? 0.16 : 0.12)
                        border.color: Qt.rgba(stCol.r, stCol.g, stCol.b, 0.35)
                        border.width: 1

                        Text {
                            id: keyStateText
                            anchors.centerIn: parent
                            text: root.hasRootKey ? "Installed" : "Not Installed"
                            color: parent.stCol
                            font.pixelSize: Theme.sp(11)
                            font.weight: Font.Medium
                        }
                    }
                }

                TinexusSettingRow {
                    title: "Trusted Hash Overrides"
                    subtitle: root.overridesCount === 0
                              ? "No manual SHA-256 overrides saved"
                              : (root.overridesCount + " manually allowed binary hash(es)")
                    showSeparator: false

                    TinexusButton {
                        text: "Clear Overrides"
                        iconName: "window-close-symbolic"
                        enabled: root.overridesCount > 0
                        destructive: root.overridesCount > 0
                        onClicked: if (typeof bridge !== "undefined") bridge.clearTrustedOverrides()
                    }
                }
            }
        }

        // ── Section 2: Unverified Applications (shown when any detected) ───
        Text {
            visible: root.unverifiedCount > 0
            text: "Unverified Applications"
            color: root.pal.textSecondary
            font.pixelSize: Theme.sp(12)
            font.weight: Font.DemiBold
            Layout.leftMargin: 4
            Layout.topMargin: 2
        }

        TinexusCard {
            visible: root.unverifiedCount > 0
            Layout.fillWidth: true
            implicitHeight: unverifiedCol.implicitHeight

            ColumnLayout {
                id: unverifiedCol
                anchors.fill: parent
                spacing: 0

                Repeater {
                    model: root.unverifiedList

                    delegate: TinexusSettingRow {
                        required property var modelData
                        required property int index

                        title: modelData.name || "Unknown Binary"
                        subtitle: (modelData.reason || "Untrusted signature")
                                  + (modelData.hash ? (" · SHA-256: " + modelData.hash.substring(0, 14) + "...") : "")
                        showSeparator: index < root.unverifiedCount - 1

                        TinexusButton {
                            text: "Trust & Allow"
                            iconName: "emblem-ok-symbolic"
                            primary: true
                            onClicked: if (typeof bridge !== "undefined") bridge.trustApp(modelData.hash)
                        }
                    }
                }
            }
        }

        Item { height: 14 }
    }
}
