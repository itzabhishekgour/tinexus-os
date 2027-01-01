// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// calamares-navigation.qml — Tinexus OS Custom Calamares Bottom Bar
// Styled with Tinexus Dusk / Daylight tokens via showTheme.js
// ============================================================================
import io.calamares.ui 1.0
import io.calamares.core 1.0
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "showTheme.js" as SlideTheme

Rectangle {
    id: navigationBar
    color: SlideTheme.bg
    implicitHeight: 72
    height: 72

    readonly property bool isFinishedStep: !ViewManager.backAndNextVisible
                                           && ViewManager.quitVisible
                                           && stepRepeater.count > 0
                                           && ViewManager.currentStepIndex >= (stepRepeater.count - 1)
    readonly property bool showPrimaryNext: ViewManager.backAndNextVisible
    readonly property bool showPrimaryQuit: !ViewManager.backAndNextVisible && ViewManager.quitVisible
    readonly property bool primaryIsAccent: showPrimaryNext || isFinishedStep

    function cleanLabel(raw, fallbackText) {
        if (!raw || raw.length === 0) {
            return fallbackText
        }
        return raw.replace(/&/g, "")
    }

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: SlideTheme.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 28
        anchors.rightMargin: 28
        spacing: 16

        Button {
            id: backButton
            visible: ViewManager.backAndNextVisible
            enabled: ViewManager.backEnabled
            text: navigationBar.cleanLabel(ViewManager.backLabel, qsTr("Back"))
            implicitHeight: 42
            implicitWidth: Math.max(96, backLabelText.implicitWidth + 44)
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: text
            onClicked: ViewManager.back()

            contentItem: Text {
                id: backLabelText
                text: backButton.text
                color: backButton.enabled ? SlideTheme.textPrimary : SlideTheme.textDisabled
                font.family: "Inter"
                font.pixelSize: 14
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            background: Rectangle {
                radius: 12
                color: !backButton.enabled
                       ? SlideTheme.bg
                       : backButton.down
                         ? SlideTheme.pressedFill
                         : backButton.hovered
                           ? SlideTheme.hoverFill
                           : SlideTheme.cardBg
                border.width: backButton.activeFocus ? 2 : 1
                border.color: backButton.activeFocus ? SlideTheme.accent : SlideTheme.border
            }
        }

        Item {
            visible: !ViewManager.backAndNextVisible
            implicitWidth: 96
            implicitHeight: 42
        }

        Item {
            Layout.fillWidth: true
            implicitHeight: 16

            Row {
                anchors.centerIn: parent
                spacing: 8

                Repeater {
                    id: stepRepeater
                    model: ViewManager

                    delegate: Rectangle {
                        required property int index
                        readonly property bool isCurrent: index === ViewManager.currentStepIndex
                        readonly property bool isCompleted: index < ViewManager.currentStepIndex
                        height: 6
                        width: isCurrent ? 24 : 6
                        radius: 3
                        color: isCurrent
                               ? SlideTheme.accent
                               : isCompleted
                                 ? SlideTheme.textSecondary
                                 : SlideTheme.dotInactive

                        Behavior on color {
                            ColorAnimation { duration: 150 }
                        }
                    }
                }
            }
        }

        Button {
            id: primaryButton
            visible: navigationBar.showPrimaryNext || navigationBar.showPrimaryQuit
            enabled: navigationBar.showPrimaryNext ? ViewManager.nextEnabled : ViewManager.quitEnabled
            text: navigationBar.showPrimaryNext
                  ? navigationBar.cleanLabel(ViewManager.nextLabel, qsTr("Continue"))
                  : navigationBar.cleanLabel(
                        ViewManager.quitLabel,
                        navigationBar.isFinishedStep ? qsTr("Done") : qsTr("Cancel"))
            implicitHeight: 42
            implicitWidth: Math.max(112, primaryLabelText.implicitWidth + 44)
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: text
            ToolTip.visible: navigationBar.showPrimaryQuit && hovered && ViewManager.quitTooltip.length > 0
            ToolTip.timeout: 5000
            ToolTip.delay: 800
            ToolTip.text: ViewManager.quitTooltip

            onClicked: {
                if (navigationBar.showPrimaryNext) {
                    ViewManager.next()
                } else {
                    ViewManager.quit()
                }
            }

            contentItem: Text {
                id: primaryLabelText
                text: primaryButton.text
                color: !primaryButton.enabled
                       ? SlideTheme.textDisabled
                       : navigationBar.primaryIsAccent
                         ? SlideTheme.accentText
                         : SlideTheme.textPrimary
                font.family: "Inter"
                font.pixelSize: 14
                font.weight: navigationBar.primaryIsAccent ? Font.DemiBold : Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            background: Rectangle {
                radius: 12
                color: !primaryButton.enabled
                       ? SlideTheme.cardBg
                       : navigationBar.primaryIsAccent
                         ? (primaryButton.down
                            ? SlideTheme.accentPressed
                            : primaryButton.hovered
                              ? SlideTheme.accentHover
                              : SlideTheme.accent)
                         : (primaryButton.down
                            ? SlideTheme.pressedFill
                            : primaryButton.hovered
                              ? SlideTheme.hoverFill
                              : SlideTheme.cardBg)
                border.width: primaryButton.activeFocus
                              ? 2
                              : (navigationBar.primaryIsAccent && primaryButton.enabled ? 0 : 1)
                border.color: primaryButton.activeFocus
                              ? SlideTheme.textPrimary
                              : SlideTheme.border
            }
        }

        Item {
            visible: !(navigationBar.showPrimaryNext || navigationBar.showPrimaryQuit)
            implicitWidth: 112
            implicitHeight: 42
        }
    }
}
