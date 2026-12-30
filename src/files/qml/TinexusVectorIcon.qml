// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// TinexusVectorIcon.qml — Resolution-Independent SVG Glyphs (tinexus-file-icons)
// Renders ONLY SVGs from assets/icons/tinexus-file-icons via image://fileicon/
// ============================================================================
import QtQuick

Item {
    id: root

    property string name: "search"
    property color color: "#FFFFFF"
    property real size: 16.0
    property bool tintEnabled: true

    implicitWidth: size
    implicitHeight: size
    width: size
    height: size

    readonly property string svgRelPath: {
        if (!name || name.length === 0) return "";
        if (name.indexOf("/") >= 0) return name;
        switch (name) {
        case "search":              return "toolbar/search";
        case "close":               return "toolbar/close";
        case "refresh":             return "toolbar/refresh";
        case "chevron-left":
        case "back":                return "toolbar/back";
        case "chevron-right":
        case "forward":             return "toolbar/forward";
        case "chevron-right-small": return "toolbar/chevron-right";
        case "chevron-down":        return "toolbar/chevron-down";
        case "arrow-up":
        case "up":                  return "toolbar/up";
        case "sort-asc":
        case "sort-desc":           return "toolbar/chevron-down";
        case "sort":                return "toolbar/sort";
        case "plus":                return "toolbar/plus";
        case "check":               return "toolbar/check";
        case "view-icons":
        case "view-grid":           return "toolbar/view-grid";
        case "view-list":           return "toolbar/view-list";
        case "view-columns":        return "toolbar/view-columns";
        case "view-gallery":        return "toolbar/view-gallery";
        case "eye":                 return "toolbar/eye";
        case "eye-off":             return "toolbar/eye-off";
        case "inspector":           return "toolbar/inspector";
        case "more":                return "toolbar/more";
        case "filter":              return "toolbar/filter";
        case "eject":               return "sidebar/eject";
        case "folder":              return "folders/folder";
        case "warning":
        case "delete-forever":      return "actions/empty-trash";
        default:                    return "toolbar/" + name;
        }
    }

    readonly property bool useTint: root.tintEnabled && !svgRelPath.startsWith("folders/") && !svgRelPath.startsWith("filetypes/")

    Image {
        id: svgImg
        anchors.fill: parent
        visible: root.svgRelPath.length > 0
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: false
        rotation: root.name === "sort-asc" ? 180 : 0
        sourceSize.width: Math.max(24, Math.round(root.size * 2.5))
        sourceSize.height: Math.max(24, Math.round(root.size * 2.5))
        source: root.svgRelPath.length > 0
                ? ("image://fileicon/" + root.svgRelPath +
                   (root.useTint ? ("?tint=" + encodeURIComponent(root.color.toString())) : ""))
                : ""
    }
}
