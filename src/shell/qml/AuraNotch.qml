// ============================================================================
// AuraNotch.qml — Reactive "Dynamic Island" Component for Tinexus Desktop
// Features: LiquidGlass material, SpringAnimation transitions,
//           Dual-state (Idle Clock/Avatar <-> Expanded Media / Visualizer)
// ============================================================================
import QtQuick
import "../../common/qml"

Item {
    id: root
    width: notchPill.width
    height: notchPill.height

    property bool expanded: state === "media"
    state: (typeof bridge !== "undefined" && bridge.notchExpanded) ? "media" : "idle"
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property var acc: Theme.accent(isDark, (typeof bridge !== "undefined") ? bridge.accentIndex : 0)

    Connections {
        target: typeof bridge !== "undefined" ? bridge : null
        function onNotchExpandedChanged() {
            root.state = bridge.notchExpanded ? "media" : "idle";
        }
    }

    readonly property bool mediaPlaying: typeof bridge !== "undefined" ? bridge.mediaPlaying : true
    readonly property string mediaTitle: typeof bridge !== "undefined" ? bridge.mediaTitle : "Stargazing"
    readonly property string mediaArtist: typeof bridge !== "undefined" ? bridge.mediaArtist : "Tinexus Sound System"
    readonly property real mediaProgress: typeof bridge !== "undefined" ? bridge.mediaProgress : 0.48
    readonly property string mediaTimeStr: typeof bridge !== "undefined" ? bridge.mediaTimeStr : "1:42 / 3:30"

    // ── Physical Spring-Driven LiquidGlass Capsule ─────────────────
    LiquidGlass {
        id: notchPill
        objectName: "centerNotchPill"
        width: 274
        height: 30
        clip: true
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        materialType: "notch"
        cornerRadius: root.expanded ? 20 : 15
        fluidOpacity: root.isDark ? (root.expanded ? 0.82 : 0.72) : (root.expanded ? 0.88 : 0.84)
        shadowEnabled: root.expanded
        Behavior on fluidOpacity {
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        onHeightChanged: {
            if (typeof bridge !== "undefined" && typeof bridge.syncOverlayGeometry === "function") {
                bridge.syncOverlayGeometry();
            }
        }

        Behavior on cornerRadius {
            NumberAnimation { duration: 180; easing.type: Easing.OutQuad }
        }

        // ─────────────────────────────────────────────────────────────
        // 1. IDLE STATE: Compact Clock + Tinexus Logo + Date Capsule
        // ─────────────────────────────────────────────────────────────
        Item {
            id: idleContent
            anchors.fill: parent
            opacity: 1.0
            visible: opacity > 0.01

            // Time Capsule text (fixed tabular width prevents per-second layout jitter)
            TextMetrics {
                id: timeMetrics
                font: timeText.font
                text: "12:00:00 PM"
            }

            Rectangle {
                id: timeCapsule
                width: Math.max(96, Math.ceil(timeMetrics.advanceWidth) + 16)
                height: 20
                radius: 10
                color: root.isDark ? Qt.rgba(0, 0, 0, 0.25) : root.pal.hoverFill
                border.color: root.pal.borderSubtle
                anchors.right: logoAvatar.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    id: timeText
                    anchors.centerIn: parent
                    text: typeof bridge !== "undefined" ? bridge.currentTime : "12:00:00 PM"
                    color: root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    font.features: ({ "tnum": 1 })
                }
            }

            // Center Glowing Emblem (strictly centered horizontally & vertically in idleContent)
            Rectangle {
                id: logoAvatar
                width: 22
                height: 22
                radius: 11
                color: avatarMouse.containsMouse ? root.acc.hover : root.acc.primary
                border.color: Qt.rgba(1, 1, 1, 0.28)
                border.width: 1.2
                anchors.centerIn: parent

                Image {
                    anchors.centerIn: parent
                    source: "image://icon/tinexus-logo"
                    width: 14
                    height: 14
                    sourceSize: Qt.size(28, 28)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                MouseArea {
                    id: avatarMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.setNotchExpanded(!bridge.notchExpanded);
                        } else {
                            root.state = (root.state === "idle" ? "media" : "idle");
                        }
                    }
                }
            }

            // Date Capsule text (triggers calendar on click)
            Rectangle {
                id: dateCapsule
                width: Math.ceil(dateText.implicitWidth) + 14
                height: 20
                radius: 10
                readonly property bool isOpen: typeof bridge !== "undefined" && bridge.calendarOpen
                color: (dateMouse.containsMouse || isOpen) ? root.pal.pressedFill : (root.isDark ? Qt.rgba(0, 0, 0, 0.25) : root.pal.hoverFill)
                border.color: root.pal.borderSubtle
                anchors.left: logoAvatar.right
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    id: dateText
                    anchors.centerIn: parent
                    text: typeof bridge !== "undefined" ? bridge.currentDate : "Mon, Sep 14"
                    color: (dateMouse.containsMouse || dateCapsule.isOpen) ? root.acc.primary : root.pal.textPrimary
                    font.family: "Inter"
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                }

                MouseArea {
                    id: dateMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof bridge !== "undefined") {
                            bridge.toggleCalendar();
                        }
                    }
                }
            }
        }

        // ─────────────────────────────────────────────────────────────
        // 2. MEDIA / ACTIVE STATE: Equalizer + Track Info + Scrubber + Controls
        // ─────────────────────────────────────────────────────────────
        Item {
            id: mediaContent
            anchors.fill: parent
            anchors.margins: 8
            opacity: 0.0
            visible: opacity > 0.01

            Row {
                anchors.fill: parent
                spacing: 12

                // ── Left: Album Art & Equalizer Visualizer ─────────────
                Item {
                    width: 48
                    height: parent.height
                    anchors.verticalCenter: parent.verticalCenter

                    Rectangle {
                        id: albumArt
                        width: 36
                        height: 36
                        radius: 8
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.pal.hoverFill
                        border.color: root.pal.borderSubtle

                        Image {
                            anchors.centerIn: parent
                            source: "image://icon/media-optical-audio-symbolic?color=" + root.acc.primary
                            width: 20
                            height: 20
                            fillMode: Image.PreserveAspectFit
                        }
                    }

                    // 4-Bar Audio Visualizer Equalizer
                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Repeater {
                            model: [
                                { minH: 4, maxH: 18, dur: 480 },
                                { minH: 6, maxH: 22, dur: 360 },
                                { minH: 3, maxH: 15, dur: 540 },
                                { minH: 5, maxH: 20, dur: 420 }
                            ]

                            delegate: Rectangle {
                                width: 2.5
                                height: modelData.minH
                                radius: 1.25
                                color: root.acc.primary
                                anchors.bottom: parent.bottom

                                SequentialAnimation on height {
                                    running: root.expanded && root.mediaPlaying
                                    loops: Animation.Infinite
                                    NumberAnimation { to: modelData.maxH; duration: modelData.dur; easing.type: Easing.InOutSine }
                                    NumberAnimation { to: modelData.minH; duration: modelData.dur; easing.type: Easing.InOutSine }
                                }
                            }
                        }
                    }
                }

                // ── Center: Track Details & Progress Scrubber ─────────
                Column {
                    width: 220
                    height: parent.height
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Row {
                        width: parent.width
                        spacing: 6

                        Text {
                            id: titleText
                            text: root.mediaTitle
                            color: root.pal.textPrimary
                            font.family: "Inter"
                            font.pixelSize: 12
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, 140)
                        }

                        Text {
                            text: "• " + root.mediaArtist
                            color: root.pal.textSecondary
                            font.family: "Inter"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            width: 70
                        }
                    }

                    // Scrubber Bar
                    Item {
                        width: parent.width
                        height: 6

                        // Track background
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width
                            height: 3
                            radius: 1.5
                            color: root.pal.borderSubtle
                        }

                        // Elapsed fill
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * Math.min(1.0, Math.max(0.0, root.mediaProgress))
                            height: 3
                            radius: 1.5
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: root.acc.primary }
                                GradientStop { position: 1.0; color: root.acc.hover }
                            }
                        }
                    }

                    // Time elapsed indicator
                    Text {
                        text: root.mediaTimeStr
                        color: root.pal.textSecondary
                        font.family: "Inter"
                        font.pixelSize: 10
                    }
                }

                // ── Right: Playback Controls ──────────────────────────
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    // Previous Track Button
                    Rectangle {
                        width: 24
                        height: 24
                        radius: 12
                        color: prevMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: "image://icon/media-skip-backward-symbolic?color=" +
                                    (prevMouse.containsMouse ? root.acc.primary : root.pal.textPrimary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: prevMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.prevMediaTrack();
                            }
                        }
                    }

                    // Play/Pause Circular Button
                    Rectangle {
                        width: 28
                        height: 28
                        radius: 14
                        color: playMouse.containsMouse ? root.acc.hover : root.acc.primary
                        border.color: root.pal.borderSubtle
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: (root.mediaPlaying
                                     ? "image://icon/media-playback-pause-symbolic?color="
                                     : "image://icon/media-playback-start-symbolic?color=") + root.acc.btn_text
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: playMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.toggleMediaPlayback();
                            }
                        }
                    }

                    // Next Track Button
                    Rectangle {
                        width: 24
                        height: 24
                        radius: 12
                        color: nextMouse.containsMouse ? root.pal.hoverFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 14
                            height: 14
                            source: "image://icon/media-skip-forward-symbolic?color=" +
                                    (nextMouse.containsMouse ? root.acc.primary : root.pal.textPrimary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: nextMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") bridge.nextMediaTrack();
                            }
                        }
                    }

                    // Compact Close / Collapse Notch Button
                    Rectangle {
                        width: 20
                        height: 20
                        radius: 10
                        color: closeMouse.containsMouse ? root.pal.pressedFill : "transparent"
                        anchors.verticalCenter: parent.verticalCenter

                        Image {
                            anchors.centerIn: parent
                            width: 10
                            height: 10
                            source: "image://icon/window-close-symbolic?color=" +
                                    (closeMouse.containsMouse ? root.pal.textPrimary : root.pal.textSecondary)
                            fillMode: Image.PreserveAspectFit
                        }

                        MouseArea {
                            id: closeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (typeof bridge !== "undefined") {
                                    bridge.setNotchExpanded(false);
                                } else {
                                    root.state = "idle";
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Double-click background to toggle notch expansion
    MouseArea {
        anchors.fill: notchPill
        z: -1
        cursorShape: Qt.PointingHandCursor
        onDoubleClicked: {
            if (typeof bridge !== "undefined") {
                bridge.setNotchExpanded(!bridge.notchExpanded);
            } else {
                root.state = (root.state === "idle" ? "media" : "idle");
            }
        }
    }

    // ── State Machine ─────────────────────────────────────────────
    states: [
        State {
            name: "idle"
            PropertyChanges { target: notchPill; width: 274; height: 30 }
            PropertyChanges { target: idleContent; opacity: 1.0 }
            PropertyChanges { target: mediaContent; opacity: 0.0 }
        },
        State {
            name: "media"
            PropertyChanges { target: notchPill; width: 420; height: 68 }
            PropertyChanges { target: idleContent; opacity: 0.0 }
            PropertyChanges { target: mediaContent; opacity: 1.0 }
        }
    ]

    // ── Critically-Damped Physical Spring Transitions ───────────────
    transitions: [
        Transition {
            from: "idle"; to: "media"
            ParallelAnimation {
                SpringAnimation {
                    target: notchPill
                    properties: "width,height"
                    spring: 5.8
                    damping: 0.86
                    epsilon: 0.25
                }
                NumberAnimation {
                    target: idleContent
                    property: "opacity"
                    duration: 100
                    easing.type: Easing.InCubic
                }
                SequentialAnimation {
                    PauseAnimation { duration: 50 }
                    NumberAnimation {
                        target: mediaContent
                        property: "opacity"
                        duration: 150
                        easing.type: Easing.OutCubic
                    }
                }
            }
        },
        Transition {
            from: "media"; to: "idle"
            ParallelAnimation {
                SpringAnimation {
                    target: notchPill
                    properties: "width,height"
                    spring: 5.8
                    damping: 0.86
                    epsilon: 0.25
                }
                NumberAnimation {
                    target: mediaContent
                    property: "opacity"
                    duration: 90
                    easing.type: Easing.InCubic
                }
                SequentialAnimation {
                    PauseAnimation { duration: 40 }
                    NumberAnimation {
                        target: idleContent
                        property: "opacity"
                        duration: 150
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }
    ]
}
