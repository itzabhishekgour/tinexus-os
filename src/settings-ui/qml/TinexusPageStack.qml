// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Controls

StackView {
    id: root
    clip: true

    readonly property bool reduceMotion: (typeof bridge !== "undefined" && bridge.reducedMotion === true)
    readonly property int animMs: root.reduceMotion ? 0 : 220
    readonly property bool canGoBack: root.depth > 1
    readonly property string currentSubTitle: (root.currentItem && root.currentItem.subTitle !== undefined)
                                              ? String(root.currentItem.subTitle) : ""

    function pushSubPage(comp, props) {
        if (!comp) return
        root.push(comp, props || {}, root.reduceMotion ? StackView.Immediate : StackView.PushTransition)
    }

    function popSubPage() {
        if (root.depth > 1) {
            root.pop(root.reduceMotion ? StackView.Immediate : StackView.PopTransition)
        }
    }

    function resetToRoot() {
        if (root.depth > 1) {
            root.pop(null, StackView.Immediate)
        }
    }

    pushEnter: Transition {
        enabled: !root.reduceMotion
        ParallelAnimation {
            PropertyAnimation {
                property: "x"
                from: Math.round(root.width * 0.28)
                to: 0
                duration: root.animMs
                easing.type: Easing.OutCubic
            }
            PropertyAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: Math.round(root.animMs * 0.78)
                easing.type: Easing.OutCubic
            }
        }
    }

    pushExit: Transition {
        enabled: !root.reduceMotion
        ParallelAnimation {
            PropertyAnimation {
                property: "x"
                from: 0
                to: -Math.round(root.width * 0.14)
                duration: root.animMs
                easing.type: Easing.OutCubic
            }
            PropertyAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: Math.round(root.animMs * 0.72)
                easing.type: Easing.OutCubic
            }
        }
    }

    popEnter: Transition {
        enabled: !root.reduceMotion
        ParallelAnimation {
            PropertyAnimation {
                property: "x"
                from: -Math.round(root.width * 0.14)
                to: 0
                duration: root.animMs
                easing.type: Easing.OutCubic
            }
            PropertyAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: Math.round(root.animMs * 0.78)
                easing.type: Easing.OutCubic
            }
        }
    }

    popExit: Transition {
        enabled: !root.reduceMotion
        ParallelAnimation {
            PropertyAnimation {
                property: "x"
                from: 0
                to: Math.round(root.width * 0.28)
                duration: root.animMs
                easing.type: Easing.OutCubic
            }
            PropertyAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: Math.round(root.animMs * 0.72)
                easing.type: Easing.OutCubic
            }
        }
    }

    replaceEnter: Transition {
        enabled: !root.reduceMotion
        PropertyAnimation {
            property: "opacity"
            from: 0.0
            to: 1.0
            duration: Math.round(root.animMs * 0.75)
            easing.type: Easing.OutCubic
        }
    }

    replaceExit: Transition {
        enabled: !root.reduceMotion
        PropertyAnimation {
            property: "opacity"
            from: 1.0
            to: 0.0
            duration: Math.round(root.animMs * 0.6)
            easing.type: Easing.OutCubic
        }
    }
}
