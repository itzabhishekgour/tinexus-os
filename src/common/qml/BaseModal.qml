// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// BaseModal.qml — Reusable Modal Overlay Component for Tinexus Applications
// ============================================================================
// Provides a unified theme-synced dimmed scrim backdrop, card container with
// pointer/wheel absorption, Escape + Tab focus trapping, prior focus restore,
// and standardized 155ms OutCubic / 110ms InCubic reduced-motion transitions.
// ============================================================================
import QtQuick
import QtQuick.Controls
import "."

FocusScope {
    id: root

    // ── Public API ──────────────────────────────────────────────────────────
    property bool open: false
    property bool closeOnBackdropClick: true
    property bool closeOnEscape: true
    property bool useWindowOverlay: true
    property bool darkMode: (typeof bridge === "undefined" || bridge.darkMode === undefined) ? true : bridge.darkMode
    property bool reducedMotion: Theme.motion.reducedMotion ||
                                 (typeof bridge !== "undefined" && bridge.reducedMotion === true)

    property real cardWidth: 400
    property real cardHeight: 0
    property real cardRadius: 14
    property color cardColor: pal.bgCard
    property color cardBorderColor: pal.borderHairline
    property real cardBorderWidth: 1
    property bool clipContent: false
    property real scrimOpacity: darkMode ? 0.56 : 0.34

    property Item initialFocusItem: null
    default property alias content: contentContainer.data

    signal closeRequested()
    signal opened()
    signal closed()

    readonly property var pal: Theme.palette(darkMode)
    readonly property var acc: Theme.accent(darkMode, (typeof bridge !== "undefined" && bridge && bridge.accentIndex !== undefined) ? bridge.accentIndex : 0)

    property real _animOpacity: 0.0
    property real _animScale: 0.95
    property Item _previousFocusItem: null
    readonly property bool _isBaseModal: true

    x: 0
    y: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    z: 200
    focus: open
    visible: open || _animOpacity > 0.01

    readonly property Item _overlayTarget: Overlay.overlay
    on_OverlayTargetChanged: {
        if (useWindowOverlay && _overlayTarget && parent !== _overlayTarget) {
            parent = _overlayTarget
        }
    }

    Component.onCompleted: {
        if (useWindowOverlay && Overlay.overlay && parent !== Overlay.overlay) {
            parent = Overlay.overlay
        }
        if (open) {
            _animOpacity = 1.0
            _animScale = 1.0
        }
    }

    function requestClose() {
        closeRequested()
    }

    function _isDescendant(item, ancestor) {
        var cur = item
        while (cur) {
            if (cur === ancestor) return true
            cur = cur.parent
        }
        return false
    }

    function _collectFocusable(node, outList) {
        if (!node || !node.visible || !node.enabled) return
        if (node.activeFocusOnTab === true) {
            outList.push(node)
        }
        var kids = node.children
        for (var i = 0; i < kids.length; ++i) {
            _collectFocusable(kids[i], outList)
        }
    }

    function _isArrowNavHost(item) {
        if (!item) return false
        var cur = item
        while (cur && cur !== root) {
            if (cur.cursorPosition !== undefined && cur.text !== undefined) return true
            if (cur.currentIndex !== undefined && cur.count !== undefined) return true
            if (cur.from !== undefined && cur.to !== undefined && cur.value !== undefined) return true
            if (cur.contentY !== undefined && cur.contentHeight !== undefined) return true
            cur = cur.parent
        }
        return false
    }

    function _stepFocus(delta) {
        var focusables = []
        _collectFocusable(contentContainer, focusables)
        if (focusables.length === 0) {
            root.forceActiveFocus()
            return
        }
        var win = Window.window
        var active = win ? win.activeFocusItem : null
        var idx = -1
        for (var i = 0; i < focusables.length; ++i) {
            if (focusables[i] === active) {
                idx = i
                break
            }
        }
        var nextIdx = idx < 0
            ? (delta > 0 ? 0 : focusables.length - 1)
            : (idx + delta + focusables.length) % focusables.length
        focusables[nextIdx].forceActiveFocus()
    }

    function _unwrapNonModalFocus(item) {
        var candidate = item
        var guard = 0
        while (candidate && guard < 8) {
            ++guard
            var p = candidate
            var ownerModal = null
            while (p) {
                if (p._isBaseModal === true) {
                    ownerModal = p
                    break
                }
                p = p.parent
            }
            if (!ownerModal) {
                return candidate
            }
            candidate = ownerModal._previousFocusItem
        }
        return null
    }

    function _restorePriorFocus() {
        var prev = root._previousFocusItem
        root._previousFocusItem = null
        if (prev && prev.visible && prev.enabled) {
            prev.forceActiveFocus()
        }
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation {
            target: root
            property: "_animOpacity"
            to: 1.0
            duration: root.reducedMotion ? 0 : 155
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: root
            property: "_animScale"
            to: 1.0
            duration: root.reducedMotion ? 0 : 155
            easing.type: Easing.OutCubic
        }
    }

    ParallelAnimation {
        id: closeAnim
        NumberAnimation {
            target: root
            property: "_animOpacity"
            to: 0.0
            duration: root.reducedMotion ? 0 : 110
            easing.type: Easing.InCubic
        }
        NumberAnimation {
            target: root
            property: "_animScale"
            to: 0.95
            duration: root.reducedMotion ? 0 : 110
            easing.type: Easing.InCubic
        }
        onFinished: {
            if (!root.open) {
                root.closed()
            }
        }
    }

    onOpenChanged: {
        if (open) {
            closeAnim.stop()
            var win = Window.window
            var active = win ? win.activeFocusItem : null
            if (active && !_isDescendant(active, root)) {
                var target = _unwrapNonModalFocus(active)
                if (target) {
                    _previousFocusItem = target
                }
            }
            if (reducedMotion) {
                _animOpacity = 1.0
                _animScale = 1.0
            } else {
                _animScale = 0.95
                openAnim.restart()
            }
            root.forceActiveFocus()
            Qt.callLater(function() {
                if (!root.open) return
                if (root.initialFocusItem && root.initialFocusItem.visible && root.initialFocusItem.enabled) {
                    root.initialFocusItem.forceActiveFocus()
                } else {
                    var focusables = []
                    _collectFocusable(contentContainer, focusables)
                    if (focusables.length > 0) {
                        focusables[0].forceActiveFocus()
                    } else {
                        root.forceActiveFocus()
                    }
                }
                root.opened()
            })
        } else {
            openAnim.stop()
            if (reducedMotion) {
                _animOpacity = 0.0
                _animScale = 0.95
                _restorePriorFocus()
                root.closed()
            } else {
                closeAnim.restart()
                _restorePriorFocus()
            }
        }
    }

    Keys.onEscapePressed: (event) => {
        if (root.open) {
            event.accepted = true
            if (root.closeOnEscape) {
                root.requestClose()
            }
        }
    }

    Keys.onTabPressed: (event) => {
        if (root.open) {
            event.accepted = true
            _stepFocus(1)
        }
    }

    Keys.onBacktabPressed: (event) => {
        if (root.open) {
            event.accepted = true
            _stepFocus(-1)
        }
    }

    Keys.onLeftPressed: (event) => {
        if (!root.open) return
        var win = Window.window
        var active = win ? win.activeFocusItem : null
        if (_isArrowNavHost(active)) return
        event.accepted = true
        _stepFocus(-1)
    }

    Keys.onRightPressed: (event) => {
        if (!root.open) return
        var win = Window.window
        var active = win ? win.activeFocusItem : null
        if (_isArrowNavHost(active)) return
        event.accepted = true
        _stepFocus(1)
    }

    // ── Theme-Synced Dimmed Scrim Backdrop ──────────────────────────────────
    Rectangle {
        id: scrimBackdrop
        anchors.fill: parent
        color: Qt.rgba(0, 0, 0, root.scrimOpacity)
        opacity: root._animOpacity

        MouseArea {
            anchors.fill: parent
            enabled: root.open
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onPressed: (mouse) => { mouse.accepted = true }
            onWheel: (wheel) => { wheel.accepted = true }
            onClicked: {
                if (root.closeOnBackdropClick) {
                    root.requestClose()
                } else if (root.open) {
                    if (root.initialFocusItem && root.initialFocusItem.visible && root.initialFocusItem.enabled) {
                        root.initialFocusItem.forceActiveFocus()
                    } else {
                        root.forceActiveFocus()
                    }
                }
            }
        }
    }

    // ── Modal Card Frame with Built-in Input Absorber ───────────────────────
    Rectangle {
        id: cardFrame
        anchors.centerIn: parent
        width: root.cardWidth
        height: root.cardHeight > 0
                ? root.cardHeight
                : Math.max(120, Math.round(((contentContainer.children.length > 0 && contentContainer.children[0].implicitHeight > 0)
                                              ? contentContainer.children[0].implicitHeight + 36
                                              : 200)))
        radius: root.cardRadius
        color: root.cardColor
        border.color: root.cardBorderColor
        border.width: root.cardBorderWidth
        clip: root.clipContent
        opacity: root._animOpacity
        scale: root._animScale

        // Prevent internal card clicks/scrolls from leaking to the backdrop scrim
        MouseArea {
            anchors.fill: parent
            enabled: root.open
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onPressed: (mouse) => { mouse.accepted = true }
            onWheel: (wheel) => { wheel.accepted = true }
        }

        Item {
            id: contentContainer
            anchors.fill: parent
        }
    }
}
