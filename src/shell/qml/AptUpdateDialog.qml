// ============================================================================
// AptUpdateDialog.qml — Live APT Update Status & Progress Modal
// ============================================================================
import QtQuick
import QtQuick.Layouts
import "../../common/qml"

Item {
    id: root
    readonly property int shadowPad: 18
    readonly property int cardWidth: 440
    readonly property int cardHeight: 288
    width: cardWidth + shadowPad * 2
    height: cardHeight + shadowPad * 2

    readonly property bool running: typeof bridge !== "undefined" && bridge.aptUpdateRunning
    readonly property bool online: typeof bridge !== "undefined" && bridge.aptUpdateOnline
    readonly property bool succeeded: typeof bridge !== "undefined" && bridge.aptUpdateSuccess
    readonly property string statusText: typeof bridge !== "undefined" ? bridge.aptUpdateStatus : ""
    readonly property string logText: typeof bridge !== "undefined" ? bridge.aptUpdateLog : ""

    Item {
        x: root.shadowPad
        y: root.shadowPad
        width: root.cardWidth
        height: root.cardHeight

        LiquidGlass {
            anchors.fill: parent
            materialType: "popover"
            cornerRadius: 14
            blurAmount: 28
            fluidOpacity: 0.76
            shadowEnabled: true
            topSpecularOpacity: 0.14
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Image {
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    fillMode: Image.PreserveAspectFit
                    source: "image://icon/" + (root.running
                            ? "system-software-update-symbolic"
                            : (root.succeeded ? "emblem-ok-symbolic" : "dialog-warning-symbolic")) +
                            "?color=" + (root.running ? "#38BDF8" : (root.succeeded ? "#30D158" : "#FF6B6B"))
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: "APT Package Index Update"
                        color: "#FFFFFF"
                        font.family: "Inter"
                        font.pixelSize: 15
                        font.bold: true
                    }

                    Text {
                        text: root.statusText
                        color: !root.online && !root.running ? "#FF8A80" : Qt.rgba(1, 1, 1, 0.72)
                        font.family: "Inter"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
            }

            // Indeterminate progress bar while apt-get update executes
            Rectangle {
                Layout.fillWidth: true
                height: 4
                radius: 2
                color: Qt.rgba(1, 1, 1, 0.12)
                clip: true

                Rectangle {
                    id: barFill
                    height: parent.height
                    radius: 2
                    width: root.running ? parent.width * 0.35 : (root.succeeded ? parent.width : 0)
                    color: root.running ? "#0A84FF" : (root.succeeded ? "#30D158" : "#EF4444")
                    x: 0

                    SequentialAnimation on x {
                        loops: Animation.Infinite
                        running: root.running
                        NumberAnimation { from: -160; to: 420; duration: 1100; easing.type: Easing.InOutQuad }
                    }
                }
            }

            // Live terminal output log area
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 8
                color: Qt.rgba(0, 0, 0, 0.36)
                border.color: Qt.rgba(1, 1, 1, 0.09)
                border.width: 1
                clip: true

                Flickable {
                    id: logFlick
                    anchors.fill: parent
                    anchors.margins: 8
                    contentWidth: width
                    contentHeight: logArea.implicitHeight
                    clip: true

                    onContentHeightChanged: {
                        if (contentHeight > height) {
                            contentY = contentHeight - height
                        }
                    }

                    Text {
                        id: logArea
                        width: logFlick.width
                        text: root.logText.length > 0 ? root.logText : "Waiting for status..."
                        color: Qt.rgba(1, 1, 1, 0.85)
                        font.family: "JetBrains Mono"
                        font.pixelSize: 11
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 104
                    height: 30
                    radius: 8
                    visible: !root.running
                    color: retryMouse.containsMouse ? Qt.rgba(10 / 255.0, 132 / 255.0, 255 / 255.0, 0.9) : "#0A84FF"

                    Text {
                        anchors.centerIn: parent
                        text: "Run Again"
                        color: "#FFFFFF"
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: retryMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.requestAptUpdate()
                        }
                    }
                }

                Rectangle {
                    width: 100
                    height: 30
                    radius: 8
                    color: closeMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.12)
                    border.color: Qt.rgba(1, 1, 1, 0.15)
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: root.running ? "Cancel" : "Close"
                        color: "#FFFFFF"
                        font.family: "Inter"
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }

                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (typeof bridge !== "undefined") bridge.closeAptUpdate()
                        }
                    }
                }
            }
        }
    }
}
