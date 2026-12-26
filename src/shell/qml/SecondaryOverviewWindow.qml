// SPDX-License-Identifier: GPL-2.0-or-later
// Secondary screen Overview cover (Overview covers every screen; clicking exits cleanly)
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    visible: wantOpen || fadeOpacity > 0.01
    width: Screen.width > 0 ? Screen.width : 1280
    height: Screen.height > 0 ? Screen.height : 720

    property string outputLabel: ""
    readonly property bool isDark: (typeof bridge === "undefined") ? true : bridge.darkMode
    readonly property var pal: Theme.palette(isDark)
    readonly property bool wantOpen: typeof bridge !== "undefined" && bridge.appGridOpen
    property real fadeOpacity: wantOpen ? 1.0 : 0.0
    visible: wantOpen || fadeOpacity > 0.01

    NumberAnimation on fadeOpacity {
        id: secFadeAnim
        duration: 180
        easing.type: Easing.OutCubic
    }
    onWantOpenChanged: {
        secFadeAnim.stop();
        secFadeAnim.to = wantOpen ? 1.0 : 0.0;
        secFadeAnim.start();
    }

    Rectangle {
        anchors.fill: parent
        color: win.isDark ? Qt.rgba(12/255, 16/255, 24/255, 0.72) : Qt.rgba(235/255, 240/255, 246/255, 0.72)
        opacity: win.fadeOpacity

        MouseArea {
            anchors.fill: parent
            onClicked: {
                if (typeof bridge !== "undefined" && typeof bridge.closeAllFlyouts === "function") {
                    bridge.closeAllFlyouts();
                }
            }
        }

        Column {
            anchors.centerIn: parent
            spacing: 12

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: win.outputLabel.length > 0 ? win.outputLabel : "Display"
                color: win.pal.textPrimary
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                radius: 12
                color: win.isDark ? Qt.rgba(30/255, 36/255, 48/255, 0.85) : Qt.rgba(1, 1, 1, 0.85)
                border.color: win.pal.borderHairline
                border.width: 1
                width: Math.min(480, win.width - 80)
                height: Math.max(88, wsHint.implicitHeight + 36)

                Text {
                    id: wsHint
                    anchors.centerIn: parent
                    width: parent.width - 36
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: win.pal.textSecondary
                    font.pixelSize: 13
                    text: {
                        const cards = (typeof bridge !== "undefined" && bridge.workspaceCardsModel) ? bridge.workspaceCardsModel : [];
                        const activeId = (typeof bridge !== "undefined") ? bridge.activeWorkspaceId : 1;
                        let winCount = 0;
                        for (let i = 0; i < cards.length; ++i) {
                            if (cards[i].wsId === activeId && cards[i].windows) {
                                winCount = cards[i].windows.length;
                                break;
                            }
                        }
                        return "Overview active · " + winCount + " window(s) in current Space\nClick anywhere or press Esc to return";
                    }
                }
            }
        }
    }
}
