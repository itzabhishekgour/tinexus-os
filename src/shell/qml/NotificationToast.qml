// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// NotificationToast.qml — Floating Toast Alert for tinexus-shell
// Ref: docs/05_UI_UX_GUIDELINES.md §6.1, §6.4
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    width: 350
    height: 76
    function safeIconName(raw) {
        if (!raw || String(raw).length === 0) return "dialog-information-symbolic"
        const s = String(raw)
        const q = s.search(/[?#]/)
        const cleaned = (q >= 0 ? s.slice(0, q) : s).trim()
        return cleaned.length > 0 ? cleaned : "dialog-information-symbolic"
    }

    property bool wantVisible: typeof bridge !== "undefined" && bridge.toastVisible
    property real slideX: 28.0
    property real swipeX: 0.0
    property bool _maskAboveThreshold: false
    onOpacityChanged: {
        const above = opacity > 0.005;
        if (above !== _maskAboveThreshold) {
            _maskAboveThreshold = above;
            if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                bridge.syncOverlayGeometry();
            }
        }
    }
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)
    signal dismissAnimationFinished()

    visible: opacity > 0.01 || wantVisible
    opacity: 0.0
    transform: Translate { x: root.slideX + root.swipeX }

    ParallelAnimation {
        id: enterAnim
        NumberAnimation { target: root; property: "opacity"; to: 1.0; duration: 180; easing.type: Easing.OutCubic }
        NumberAnimation { target: root; property: "slideX"; to: 0.0; duration: 200; easing.type: Easing.OutCubic }
    }

    ParallelAnimation {
        id: exitAnim
        NumberAnimation { target: root; property: "opacity"; to: 0.0; duration: 140; easing.type: Easing.InCubic }
        NumberAnimation { target: root; property: "slideX"; to: 36.0; duration: 140; easing.type: Easing.InCubic }
        onFinished: {
            if (!root.wantVisible) {
                root.dismissAnimationFinished();
            }
        }
    }

    NumberAnimation {
        id: swipeBackAnim
        target: root
        property: "swipeX"
        to: 0.0
        duration: 160
        easing.type: Easing.OutCubic
    }

    onWantVisibleChanged: {
        if (wantVisible) {
            exitAnim.stop();
            swipeBackAnim.stop();
            swipeX = 0.0;
            enterAnim.restart();
        } else if (opacity > 0.01) {
            enterAnim.stop();
            exitAnim.restart();
        } else {
            dismissAnimationFinished();
        }
    }

    Component.onCompleted: {
        if (wantVisible) {
            enterAnim.restart();
        } else {
            Qt.callLater(root.dismissAnimationFinished);
        }
    }

    DragHandler {
        target: null
        yAxis.enabled: false
        onTranslationChanged: {
            if (active) {
                root.swipeX = Math.max(0.0, translation.x);
            }
        }
        onActiveChanged: {
            if (!active) {
                if (root.swipeX > 70.0 && typeof bridge !== "undefined") {
                    bridge.dismissToast();
                } else {
                    swipeBackAnim.restart();
                }
            }
        }
    }

    JellyFluid {
        id: toastBg
        anchors.fill: parent
        materialType: "popover"
        jellyStyleV1: true
        jellyEnabled: true
        jellyOpen: root.wantVisible
        openEdge: "top"
        elevation: 2
        darkMode: root.isDark
        accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
        cornerRadius: Theme.jelly.radiusPopup
        traceLabel: "NotificationToast"
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            if (typeof bridge !== "undefined") {
                bridge.dismissToast();
                bridge.notificationsOpen = true;
            }
        }
    }

    Row {
        anchors.fill: parent
        anchors.margins: Theme.jelly.pad
        spacing: Theme.jelly.spaceSm
        z: 2

        // App Icon Badge (38x38)
        Rectangle {
            width: 38
            height: 38
            radius: Theme.jelly.radiusRow
            anchors.verticalCenter: parent.verticalCenter
            color: root.acc.selected_tint
            border.color: root.pal.borderSubtle

            Image {
                anchors.centerIn: parent
                width: 22
                height: 22
                sourceSize: Qt.size(22, 22)
                source: "image://icon/" + root.safeIconName(typeof bridge !== "undefined" ? bridge.toastIcon : "") + "?color=" + encodeURIComponent(root.acc.primary)
                fillMode: Image.PreserveAspectFit
            }
        }

        // Text details (Title + Body)
        Column {
            width: parent.width - 38 - Theme.jelly.spaceSm * 2 - 22
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Text {
                text: typeof bridge !== "undefined" ? bridge.toastTitle : ""
                textFormat: Text.PlainText
                color: root.pal.textPrimary
                font.family: "Inter"
                font.pixelSize: 13
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                width: parent.width
            }

            Text {
                text: typeof bridge !== "undefined" ? bridge.toastMessage : ""
                textFormat: Text.PlainText
                color: root.pal.glassTextSecondary
                font.family: "Inter"
                font.pixelSize: 11
                font.weight: Font.Normal
                elide: Text.ElideRight
                maximumLineCount: 2
                wrapMode: Text.WrapAnywhere
                width: parent.width
            }
        }

        // Close / Dismiss 'X' Button
        Rectangle {
            width: 22
            height: 22
            radius: 11
            color: closeMouse.containsMouse ? root.pal.pressedFill : root.pal.hoverFill
            anchors.verticalCenter: parent.verticalCenter

            Text {
                anchors.centerIn: parent
                text: "✕"
                color: closeMouse.containsMouse ? root.pal.textPrimary : root.pal.glassTextSecondary
                font.pixelSize: 10
                font.bold: true
            }

            MouseArea {
                id: closeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (typeof bridge !== "undefined") {
                        bridge.dismissToast();
                    }
                }
            }
        }
    }
}
