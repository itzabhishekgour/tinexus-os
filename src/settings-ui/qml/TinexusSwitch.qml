// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// TinexusSwitch.qml — JellyFluid v1 Toggle Switch (58x34 track, 28px/36px knob)
// Ref: docs/JELLYFLUID.md
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    implicitWidth: Theme.jelly.switchW
    implicitHeight: Theme.jelly.switchH
    width: implicitWidth
    height: implicitHeight
    activeFocusOnTab: root.enabled
    Accessible.role: Accessible.CheckBox
    Accessible.checked: root.checked

    property bool checked: false
    property bool optimisticToggle: false
    property bool reducedMotion: Theme.motion.reducedMotion ||
                                 (typeof bridge !== "undefined" && bridge && bridge.reducedMotion === true)
    signal toggled(bool checked)

    function toggleSwitch() {
        if (!root.enabled) return
        var next = !root.checked
        if (root.optimisticToggle) {
            root.checked = next
        }
        root.toggled(next)
    }

    Keys.onReturnPressed: (event) => { root.toggleSwitch(); event.accepted = true }
    Keys.onEnterPressed: (event) => { root.toggleSwitch(); event.accepted = true }
    Keys.onSpacePressed: (event) => { root.toggleSwitch(); event.accepted = true }

    readonly property bool isDark: (typeof bridge === "undefined" || !bridge) ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0)

    property real _knobScaleX: 1.0
    property real _knobScaleY: 1.0

    opacity: enabled ? 1.0 : 0.45

    onCheckedChanged: {
        if (!root.reducedMotion) {
            squashAnim.restart()
        } else {
            squashAnim.stop()
            root._knobScaleX = 1.0
            root._knobScaleY = 1.0
        }
    }

    // 600ms squash keyframes: 1.42x0.78 (30%), 0.86x1.14 (58%), 1.07x0.94 (78%), 1x1
    ParallelAnimation {
        id: squashAnim
        SequentialAnimation {
            NumberAnimation { target: root; property: "_knobScaleX"; to: 1.42; duration: 180; easing.type: Easing.OutQuad }
            NumberAnimation { target: root; property: "_knobScaleX"; to: 0.86; duration: 168; easing.type: Easing.InOutQuad }
            NumberAnimation { target: root; property: "_knobScaleX"; to: 1.07; duration: 120; easing.type: Easing.InOutQuad }
            NumberAnimation { target: root; property: "_knobScaleX"; to: 1.00; duration: 132; easing.type: Easing.OutCubic }
        }
        SequentialAnimation {
            NumberAnimation { target: root; property: "_knobScaleY"; to: 0.78; duration: 180; easing.type: Easing.OutQuad }
            NumberAnimation { target: root; property: "_knobScaleY"; to: 1.14; duration: 168; easing.type: Easing.InOutQuad }
            NumberAnimation { target: root; property: "_knobScaleY"; to: 0.94; duration: 120; easing.type: Easing.InOutQuad }
            NumberAnimation { target: root; property: "_knobScaleY"; to: 1.00; duration: 132; easing.type: Easing.OutCubic }
        }
    }

    Rectangle {
        id: track
        anchors.fill: parent
        radius: root.height * 0.5
        color: root.checked ? root.acc.primary : root.pal.borderHairline
        border.color: root.checked
                      ? Qt.rgba(Qt.color(root.pal.jellyHighlight).r, Qt.color(root.pal.jellyHighlight).g, Qt.color(root.pal.jellyHighlight).b, 0.28)
                      : root.pal.borderHairline
        border.width: 1

        Behavior on color {
            ColorAnimation { duration: root.reducedMotion ? 0 : 180; easing.type: Easing.OutCubic }
        }

        // Thumb contact shadow (warm stone)
        Rectangle {
            x: thumb.x
            y: thumb.y + 2
            width: thumb.width
            height: thumb.height
            radius: thumb.radius
            color: Qt.rgba(Qt.color(root.pal.shadowColor).r, Qt.color(root.pal.shadowColor).g, Qt.color(root.pal.shadowColor).b, root.isDark ? 0.30 : 0.16)
            transform: Scale {
                origin.x: thumb.width * 0.5
                origin.y: thumb.height * 0.5
                xScale: root.reducedMotion ? 1.0 : root._knobScaleX
                yScale: root.reducedMotion ? 1.0 : root._knobScaleY
            }
        }

        Rectangle {
            id: thumb
            readonly property real pad: (root.height - Theme.jelly.switchKnob) * 0.5
            width: mouseArea.pressed ? Theme.jelly.switchKnobPressed : Theme.jelly.switchKnob
            height: Theme.jelly.switchKnob
            radius: height * 0.5
            y: pad
            x: root.checked ? (root.width - width - pad) : pad
            border.color: Qt.rgba(Qt.color(root.pal.shadowColor).r, Qt.color(root.pal.shadowColor).g, Qt.color(root.pal.shadowColor).b, 0.12)
            border.width: 1

            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0.0; color: root.pal.jellyKnobTop }
                GradientStop {
                    position: 1.0
                    color: Qt.rgba(
                        Qt.color(root.pal.jellyKnobTop).r * 0.80 + Qt.color(root.acc.primary).r * 0.20,
                        Qt.color(root.pal.jellyKnobTop).g * 0.80 + Qt.color(root.acc.primary).g * 0.20,
                        Qt.color(root.pal.jellyKnobTop).b * 0.80 + Qt.color(root.acc.primary).b * 0.20,
                        1.0
                    )
                }
            }

            transform: Scale {
                origin.x: thumb.width * 0.5
                origin.y: thumb.height * 0.5
                xScale: root.reducedMotion ? 1.0 : root._knobScaleX
                yScale: root.reducedMotion ? 1.0 : root._knobScaleY
            }

            Behavior on width {
                NumberAnimation { duration: root.reducedMotion ? 0 : Theme.jelly.pressInMs; easing.type: Easing.OutCubic }
            }
            Behavior on x {
                NumberAnimation {
                    duration: root.reducedMotion ? 0 : Theme.jelly.switchTravelMs
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.35
                }
            }
        }
    }

    Rectangle {
        visible: root.activeFocus
        anchors.fill: parent
        anchors.margins: -3
        radius: root.height * 0.5 + 3
        color: "transparent"
        border.color: root.acc.focus_ring
        border.width: 2
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        enabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.toggleSwitch()
    }
}
