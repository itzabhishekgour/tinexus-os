// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// DesktopMenuWindow.qml — Dedicated LayerOverlay window for the desktop context
// menu so compositor Dual-Kawase blur runs strictly behind the menu surface
// instead of blurring the menu's own pixels.
// ============================================================================
import QtQuick
import QtQuick.Window
import "../../common/qml"

Window {
    id: menuWin
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
    title: "Tinexus Desktop Menu"

    property bool menuOpen: false
    property real anchorX: 0
    property real anchorY: 0
    property bool darkMode: true
    property color accentColor: Theme.accent(darkMode, 0).primary
    property color accentBtnText: Theme.accent(darkMode, 0).btn_text
    property var menuItems: []
    property bool hadFocusThisOpen: false

    onMenuOpenChanged: {
        if (menuOpen) {
            hadFocusThisOpen = false;
        } else {
            hadFocusThisOpen = false;
        }
    }

    onActiveChanged: {
        if (active && menuOpen) {
            hadFocusThisOpen = true;
        } else if (!active && menuOpen && hadFocusThisOpen) {
            if (typeof desktopMenuHost !== "undefined" && desktopMenuHost) {
                desktopMenuHost.notifyClosed();
            } else {
                menuOpen = false;
            }
        }
    }

    TinexusContextMenu {
        id: overlayMenu
        menuOpen: menuWin.menuOpen
        anchorX: menuWin.anchorX
        anchorY: menuWin.anchorY
        darkMode: menuWin.darkMode
        accentColor: menuWin.accentColor
        accentBtnText: menuWin.accentBtnText
        compositorBlurActive: (typeof blurClient !== "undefined" && blurClient)
            ? blurClient.compositorBlurActive : false
        items: menuWin.menuItems

        iconDelegate: Component {
            TinexusVectorIcon {
                property string iconName: ""
                property color iconColor: Theme.palette(menuWin.darkMode).textSecondary
                property real iconSize: 14
                name: iconName
                size: iconSize
                color: iconColor
            }
        }

        onCloseRequested: {
            if (typeof desktopMenuHost !== "undefined" && desktopMenuHost) {
                desktopMenuHost.notifyClosed();
            } else {
                menuWin.menuOpen = false;
            }
        }

        onItemTriggered: function(itemId) {
            if (typeof desktopMenuHost !== "undefined" && desktopMenuHost) {
                desktopMenuHost.notifyItemTriggered(itemId);
            }
        }

        onMenuRectsChanged: function(mainVis, mx, my, mw, mh, mRad, mOp, subVis, sx, sy, sw, sh, sRad, sOp) {
            if (typeof blurClient !== "undefined" && blurClient) {
                blurClient.updateMenuBlurRegions(mainVis, mx, my, mw, mh, mRad, mOp,
                                                 subVis, sx, sy, sw, sh, sRad, sOp);
            }
        }
    }
}
