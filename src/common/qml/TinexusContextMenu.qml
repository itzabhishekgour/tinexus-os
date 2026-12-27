// SPDX-License-Identifier: Apache-2.0
// ============================================================================
// TinexusContextMenu.qml — Shared Theme-Styled Context Menu & Submenu Surface
// Used by tinexus-files and tinexus-desktop. Supports soft MultiEffect shadow,
// compositor blur region reporting, grouped separators, shortcut hints,
// submenus with edge flipping, and full keyboard navigation.
// ============================================================================
import QtQuick
import QtQuick.Effects
import QtQuick.Layouts

Item {
    id: root
    anchors.fill: parent
    z: 220

    property bool menuOpen: false
    property real anchorX: 0
    property real anchorY: 0
    property bool darkMode: true
    property color accentColor: Theme.accent(darkMode, 0).primary
    property color accentBtnText: Theme.accent(darkMode, 0).btn_text
    property int menuWidth: 268
    property int submenuWidth: 196
    property real cardRadius: 11
    property bool compositorBlurActive: false
    property bool modalBackdrop: true
    property bool captureKeys: true

    // Array of item descriptors:
    //   { separator: true }
    //   { id, label, icon, shortcut, enabled, danger, positive, bold, checked, submenu: [...] }
    property var items: []
    property Component iconDelegate: null
    property Component footerComponent: null
    property bool showFooter: false

    property int activeIndex: -1
    property int openSubmenuIndex: -1
    property int activeSubIndex: -1
    property real submenuAnchorY: 0

    readonly property var pal: Theme.palette(darkMode)
    readonly property color surfaceColor: compositorBlurActive
        ? (darkMode ? Qt.rgba(0.11, 0.11, 0.12, 0.68) : Qt.rgba(0.98, 0.98, 0.99, 0.72))
        : (darkMode ? Qt.rgba(0.13, 0.13, 0.14, 0.96) : Qt.rgba(0.98, 0.98, 0.99, 0.97))
    readonly property color surfaceBorder: darkMode ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.11)
    readonly property color innerHighlight: darkMode ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.65)
    readonly property color itemHoverBg: Qt.rgba(accentColor.r, accentColor.g, accentColor.b, darkMode ? 0.24 : 0.16)
    readonly property color dividerColor: darkMode ? Qt.rgba(1, 1, 1, 0.09) : Qt.rgba(0, 0, 0, 0.08)

    readonly property var activeSubmenuItems: {
        if (openSubmenuIndex < 0 || openSubmenuIndex >= items.length) return [];
        const entry = items[openSubmenuIndex];
        return (entry && entry.submenu && entry.submenu.length > 0) ? entry.submenu : [];
    }

    signal itemTriggered(string itemId, var itemData)
    signal closeRequested()
    signal menuGeometryChanged(bool visible, int x, int y, int w, int h, real radius, real opacity)
    signal menuRectsChanged(bool mainVisible, int mx, int my, int mw, int mh, real mRadius, real mOpacity,
                            bool subVisible, int sx, int sy, int sw, int sh, real sRadius, real sOpacity)

    function isRowSelectable(entry) {
        return entry && !entry.separator && entry.enabled !== false;
    }

    function firstSelectable(list) {
        if (!list) return -1;
        for (var i = 0; i < list.length; ++i) {
            if (isRowSelectable(list[i])) return i;
        }
        return -1;
    }

    function lastSelectable(list) {
        if (!list) return -1;
        for (var i = list.length - 1; i >= 0; --i) {
            if (isRowSelectable(list[i])) return i;
        }
        return -1;
    }

    function stepSelectable(list, cur, delta) {
        if (!list || list.length === 0) return -1;
        var idx = cur;
        for (var tries = 0; tries < list.length; ++tries) {
            idx = (idx + delta + list.length) % list.length;
            if (isRowSelectable(list[idx])) return idx;
        }
        return cur;
    }

    function openSubFor(idx) {
        if (idx < 0 || idx >= root.items.length) return;
        const entry = root.items[idx];
        if (!entry || !entry.submenu || entry.submenu.length === 0 || entry.enabled === false) {
            root.openSubmenuIndex = -1;
            root.activeSubIndex = -1;
            return;
        }
        var rowItem = mainRepeater.itemAt(idx);
        root.submenuAnchorY = rowItem ? rowItem.y : 0;
        root.openSubmenuIndex = idx;
        root.activeSubIndex = root.firstSelectable(entry.submenu);
        root.emitBlurGeometry();
    }

    function emitBlurGeometry() {
        var op = menuCard.opacity;
        var mainVis = root.menuOpen && op > 0.01 && menuCard.width > 0 && menuCard.height > 0;
        var subVis = mainVis && subCard.visible && subCard.width > 0 && subCard.height > 0;
        if (!mainVis) {
            root.menuGeometryChanged(false, 0, 0, 0, 0, root.cardRadius, 0.0);
            root.menuRectsChanged(false, 0, 0, 0, 0, root.cardRadius, 0.0,
                                  false, 0, 0, 0, 0, root.cardRadius, 0.0);
            return;
        }
        var mx = Math.round(menuCard.x);
        var my = Math.round(menuCard.y);
        var mw = Math.round(menuCard.width);
        var mh = Math.round(menuCard.height);
        var sx = subVis ? Math.round(subCard.x) : 0;
        var sy = subVis ? Math.round(subCard.y) : 0;
        var sw = subVis ? Math.round(subCard.width) : 0;
        var sh = subVis ? Math.round(subCard.height) : 0;
        root.menuGeometryChanged(true, mx, my, mw, mh, root.cardRadius, op);
        root.menuRectsChanged(true, mx, my, mw, mh, root.cardRadius, op,
                              subVis, sx, sy, sw, sh, root.cardRadius, subVis ? op : 0.0);
    }

    function focusFirstItem() {
        activeIndex = firstSelectable(items);
        if (captureKeys) keyScope.forceActiveFocus();
    }

    onMenuOpenChanged: {
        if (menuOpen) {
            openSubmenuIndex = -1;
            activeSubIndex = -1;
            activeIndex = -1;
            if (captureKeys) {
                Qt.callLater(function() {
                    if (root.menuOpen) keyScope.forceActiveFocus();
                });
            }
            Qt.callLater(root.emitBlurGeometry);
        } else {
            openSubmenuIndex = -1;
            activeSubIndex = -1;
            activeIndex = -1;
            root.emitBlurGeometry();
        }
    }

    onItemsChanged: {
        if (menuOpen) {
            openSubmenuIndex = -1;
            activeSubIndex = -1;
            activeIndex = -1;
            Qt.callLater(root.emitBlurGeometry);
        }
    }

    MouseArea {
        id: backdropCatcher
        anchors.fill: parent
        visible: root.menuOpen && root.modalBackdrop
        enabled: visible
        acceptedButtons: Qt.AllButtons
        onPressed: root.closeRequested()
    }

    FocusScope {
        id: keyScope
        anchors.fill: parent
        focus: root.menuOpen && root.captureKeys

        Keys.onPressed: function(event) {
            if (!root.menuOpen) return;
            if (event.key === Qt.Key_Escape) {
                if (root.openSubmenuIndex >= 0) {
                    root.openSubmenuIndex = -1;
                    root.activeSubIndex = -1;
                    root.emitBlurGeometry();
                } else {
                    root.closeRequested();
                }
                event.accepted = true;
                return;
            }
            if (root.openSubmenuIndex >= 0 && root.activeSubmenuItems.length > 0) {
                if (event.key === Qt.Key_Down) {
                    root.activeSubIndex = root.stepSelectable(root.activeSubmenuItems, root.activeSubIndex, 1);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Up) {
                    root.activeSubIndex = root.stepSelectable(root.activeSubmenuItems, root.activeSubIndex, -1);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Home) {
                    root.activeSubIndex = root.firstSelectable(root.activeSubmenuItems);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_End) {
                    root.activeSubIndex = root.lastSelectable(root.activeSubmenuItems);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Left) {
                    root.openSubmenuIndex = -1;
                    root.activeSubIndex = -1;
                    root.emitBlurGeometry();
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                    const subItem = root.activeSubmenuItems[root.activeSubIndex];
                    if (root.isRowSelectable(subItem)) {
                        const subId = subItem.id || "";
                        root.itemTriggered(subId, subItem);
                        root.closeRequested();
                    }
                    event.accepted = true;
                    return;
                }
            } else {
                if (event.key === Qt.Key_Down) {
                    root.activeIndex = (root.activeIndex < 0)
                        ? root.firstSelectable(root.items)
                        : root.stepSelectable(root.items, root.activeIndex, 1);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Up) {
                    root.activeIndex = (root.activeIndex < 0)
                        ? root.lastSelectable(root.items)
                        : root.stepSelectable(root.items, root.activeIndex, -1);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Home) {
                    root.activeIndex = root.firstSelectable(root.items);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_End) {
                    root.activeIndex = root.lastSelectable(root.items);
                    event.accepted = true;
                    return;
                }
                if (event.key === Qt.Key_Right && root.activeIndex >= 0) {
                    const cur = root.items[root.activeIndex];
                    if (cur && cur.submenu && cur.submenu.length > 0 && cur.enabled !== false) {
                        root.openSubFor(root.activeIndex);
                    }
                    event.accepted = true;
                    return;
                }
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && root.activeIndex >= 0) {
                    const item = root.items[root.activeIndex];
                    if (root.isRowSelectable(item)) {
                        if (item.submenu && item.submenu.length > 0) {
                            root.openSubFor(root.activeIndex);
                        } else {
                            const itemId = item.id || "";
                            root.itemTriggered(itemId, item);
                            root.closeRequested();
                        }
                    }
                    event.accepted = true;
                    return;
                }
            }
        }
    }

    component MenuRow: Rectangle {
        id: row
        required property var entry
        required property int rowIndex
        property bool isActive: false
        property bool isSubmenuRow: false
        signal activated()
        signal hovered()

        readonly property bool isSep: Boolean(entry && entry.separator === true)
        readonly property bool isEnabled: Boolean(entry && !isSep && entry.enabled !== false)
        readonly property bool hasSub: Boolean(entry && entry.submenu && entry.submenu.length > 0)
        readonly property bool isDanger: Boolean(entry && entry.danger === true)
        readonly property bool isPositive: Boolean(entry && entry.positive === true)
        readonly property bool isChecked: Boolean(entry && entry.checked === true)
        readonly property bool isBold: Boolean(entry && entry.bold === true)

        width: parent ? parent.width : root.menuWidth - 12
        height: isSep ? 9 : 28
        radius: 6
        color: {
            if (isSep || !isEnabled || !isActive) return "transparent";
            if (isDanger) return root.pal.error;
            if (isPositive) return root.pal.success;
            return root.itemHoverBg;
        }
        opacity: isSep ? 1.0 : (isEnabled ? 1.0 : 0.42)

        readonly property color fgColor: {
            if (isActive && isEnabled && (isDanger || isPositive)) return "#FFFFFF";
            if (isDanger) return root.pal.error;
            if (isPositive) return root.pal.success;
            return root.pal.textPrimary;
        }

        Rectangle {
            visible: row.isSep
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            height: 1
            color: root.dividerColor
        }

        RowLayout {
            visible: !row.isSep
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            Item {
                Layout.preferredWidth: 15
                Layout.preferredHeight: 15
                visible: Boolean(row.entry && (row.entry.icon || row.isChecked))
                         || (row.isSubmenuRow && Boolean(row.entry))

                Loader {
                    id: iconLoader
                    anchors.centerIn: parent
                    active: row.entry && Boolean(row.entry.icon) && root.iconDelegate !== null
                    sourceComponent: root.iconDelegate
                    function syncIconProps() {
                        if (!item || !row.entry) return;
                        item.iconName = row.entry.icon || "";
                        item.iconColor = (row.isDanger || row.isPositive)
                            ? row.fgColor
                            : (row.isChecked ? root.accentColor : root.pal.textSecondary);
                        item.iconSize = 14;
                    }
                    onLoaded: syncIconProps()
                    Connections {
                        target: row
                        function onFgColorChanged() { iconLoader.syncIconProps(); }
                        function onIsCheckedChanged() { iconLoader.syncIconProps(); }
                        function onEntryChanged() { iconLoader.syncIconProps(); }
                    }
                    Connections {
                        target: root
                        function onAccentColorChanged() { iconLoader.syncIconProps(); }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: row.isChecked && !(row.entry && row.entry.icon && root.iconDelegate !== null)
                    text: "✓"
                    color: (row.isActive && (row.isDanger || row.isPositive)) ? "#FFFFFF" : root.accentColor
                    font.pixelSize: 12
                    font.weight: Font.Bold
                }
            }

            Text {
                Layout.fillWidth: true
                text: row.entry ? (row.entry.label || "") : ""
                textFormat: Text.PlainText
                color: row.fgColor
                font.family: "Inter"
                font.pixelSize: 12
                font.weight: row.isBold ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                visible: row.entry && Boolean(row.entry.shortcut) && !row.hasSub
                text: row.entry ? (row.entry.shortcut || "") : ""
                textFormat: Text.PlainText
                color: (row.isActive && (row.isDanger || row.isPositive)) ? "#FFFFFF" : root.pal.textDisabled
                font.family: "Inter"
                font.pixelSize: 11
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                visible: row.hasSub
                text: "›"
                color: row.isActive ? row.fgColor : root.pal.textSecondary
                font.pixelSize: 14
                Layout.alignment: Qt.AlignVCenter
            }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            visible: !row.isSep
            enabled: row.isEnabled
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onEntered: row.hovered()
            onClicked: row.activated()
        }
    }

    // Single-pass MultiEffect soft drop shadow with inverted rounded-rect mask so
    // the card interior stays 100% transparent for compositor backdrop blur.
    component SoftCardShadow: Item {
        id: shadowRoot
        required property Item targetCard
        property real cornerRadius: root.cardRadius
        property int shadowMargin: 36
        property real blurRadiusMax: 32
        property real yOffset: 8
        property real shadowAlpha: root.darkMode ? 0.42 : 0.20

        visible: targetCard.visible
        opacity: targetCard.opacity
        scale: targetCard.scale
        transformOrigin: targetCard.transformOrigin
        x: targetCard.x
        y: targetCard.y
        width: targetCard.width
        height: targetCard.height

        Item {
            id: casterLayer
            x: -shadowRoot.shadowMargin
            y: -shadowRoot.shadowMargin
            width: shadowRoot.width + shadowRoot.shadowMargin * 2
            height: shadowRoot.height + shadowRoot.shadowMargin * 2
            visible: false
            layer.enabled: true

            Rectangle {
                x: shadowRoot.shadowMargin
                y: shadowRoot.shadowMargin
                width: shadowRoot.width
                height: shadowRoot.height
                radius: shadowRoot.cornerRadius
                color: "#000000"
            }
        }

        MultiEffect {
            x: -shadowRoot.shadowMargin
            y: -shadowRoot.shadowMargin
            width: shadowRoot.width + shadowRoot.shadowMargin * 2
            height: shadowRoot.height + shadowRoot.shadowMargin * 2
            source: casterLayer
            autoPaddingEnabled: false
            blurMax: Math.round(shadowRoot.blurRadiusMax)
            shadowEnabled: true
            shadowColor: "#000000"
            shadowOpacity: shadowRoot.shadowAlpha
            shadowBlur: 1.0
            shadowHorizontalOffset: 0
            shadowVerticalOffset: shadowRoot.yOffset
            // Mask out the card interior so translucent blur is never darkened.
            maskEnabled: true
            maskInverted: true
            maskSource: casterLayer
            maskThresholdMin: 0.48
            maskSpreadAtMin: 0.04
        }
    }

    SoftCardShadow {
        id: menuShadow
        targetCard: menuCard
        z: 219
    }

    Rectangle {
        id: menuCard
        z: 220
        width: root.menuWidth
        height: Math.min(root.height - 40, menuCol.implicitHeight + 12)
        x: (root.anchorX + width + 20 > root.width)
           ? Math.max(20, root.anchorX - width)
           : Math.max(20, root.anchorX)
        y: (root.anchorY + height + 20 > root.height)
           ? Math.max(20, root.anchorY - height)
           : Math.max(20, root.anchorY)
        radius: root.cardRadius
        color: root.surfaceColor
        border.color: root.surfaceBorder
        border.width: 1
        opacity: root.menuOpen ? 1.0 : 0.0
        scale: root.menuOpen ? 1.0 : 0.96
        transformOrigin: Item.TopLeft
        visible: opacity > 0.01 || root.menuOpen

        Behavior on opacity {
            NumberAnimation {
                duration: root.menuOpen ? 120 : 85
                easing.type: root.menuOpen ? Easing.OutCubic : Easing.InCubic
            }
        }
        Behavior on scale {
            NumberAnimation {
                duration: root.menuOpen ? 130 : 85
                easing.type: root.menuOpen ? Easing.OutCubic : Easing.InCubic
            }
        }
        onOpacityChanged: root.emitBlurGeometry()
        onXChanged: if (root.menuOpen) root.emitBlurGeometry()
        onYChanged: if (root.menuOpen) root.emitBlurGeometry()
        onWidthChanged: if (root.menuOpen) root.emitBlurGeometry()
        onHeightChanged: if (root.menuOpen) root.emitBlurGeometry()

        // Inner top specular rim for tactile depth
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(0, root.cardRadius - 1)
            color: "transparent"
            border.color: root.innerHighlight
            border.width: 1
        }

        // Absorb clicks on card padding
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
        }

        Column {
            id: menuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 1

            Repeater {
                id: mainRepeater
                model: root.items
                delegate: MenuRow {
                    required property var modelData
                    required property int index
                    entry: modelData
                    rowIndex: index
                    isActive: root.activeIndex === index || root.openSubmenuIndex === index
                    onHovered: {
                        if (!modelData || modelData.separator || modelData.enabled === false) return;
                        root.activeIndex = index;
                        if (modelData.submenu && modelData.submenu.length > 0) {
                            root.openSubFor(index);
                        } else {
                            root.openSubmenuIndex = -1;
                            root.activeSubIndex = -1;
                        }
                    }
                    onActivated: {
                        if (!modelData || modelData.separator || modelData.enabled === false) return;
                        if (modelData.submenu && modelData.submenu.length > 0) {
                            root.openSubFor(index);
                        } else {
                            const itemId = modelData.id || "";
                            const itemData = modelData;
                            root.itemTriggered(itemId, itemData);
                            root.closeRequested();
                        }
                    }
                }
            }

            Rectangle {
                visible: root.showFooter && root.footerComponent !== null
                width: parent.width - 16
                height: 1
                anchors.horizontalCenter: parent.horizontalCenter
                color: root.dividerColor
            }

            Loader {
                id: footerLoader
                width: parent.width
                active: root.showFooter && root.footerComponent !== null
                sourceComponent: root.footerComponent
            }
        }
    }

    SoftCardShadow {
        targetCard: subCard
        shadowMargin: 32
        blurRadiusMax: 28
        yOffset: 6
        shadowAlpha: root.darkMode ? 0.38 : 0.18
        z: 220
    }

    Rectangle {
        id: subCard
        z: 221
        visible: root.menuOpen && root.openSubmenuIndex >= 0 && root.activeSubmenuItems.length > 0
        width: root.submenuWidth
        height: Math.min(root.height - 40, subCol.implicitHeight + 12)
        x: (menuCard.x + menuCard.width + width + 20 > root.width)
           ? Math.max(20, menuCard.x - width - 4)
           : Math.min(root.width - width - 20, menuCard.x + menuCard.width + 4)
        y: Math.max(20, Math.min(root.height - height - 20, menuCard.y + root.submenuAnchorY))
        radius: root.cardRadius
        color: root.surfaceColor
        border.color: root.surfaceBorder
        border.width: 1

        onVisibleChanged: root.emitBlurGeometry()
        onXChanged: if (visible) root.emitBlurGeometry()
        onYChanged: if (visible) root.emitBlurGeometry()
        onWidthChanged: if (visible) root.emitBlurGeometry()
        onHeightChanged: if (visible) root.emitBlurGeometry()

        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(0, root.cardRadius - 1)
            color: "transparent"
            border.color: root.innerHighlight
            border.width: 1
        }

        Column {
            id: subCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 1

            Repeater {
                model: root.activeSubmenuItems
                delegate: MenuRow {
                    required property var modelData
                    required property int index
                    entry: modelData
                    rowIndex: index
                    isSubmenuRow: true
                    isActive: root.activeSubIndex === index
                    onHovered: {
                        if (!modelData || modelData.separator || modelData.enabled === false) return;
                        root.activeSubIndex = index;
                    }
                    onActivated: {
                        if (!modelData || modelData.separator || modelData.enabled === false) return;
                        const itemId = modelData.id || "";
                        const itemData = modelData;
                        root.itemTriggered(itemId, itemData);
                        root.closeRequested();
                    }
                }
            }
        }
    }
}
