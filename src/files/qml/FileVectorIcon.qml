// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FileVectorIcon.qml — Resolution-Independent File, Folder & Sidebar SVG Icons
// Renders ONLY SVGs from tinexus-file-icons (plus real image thumbnails)
// ============================================================================
import QtQuick

Item {
    id: root
    property string iconKind: "file" // "folder" | "image" | "video" | "audio" | "pdf" | "code" | "archive" | "spreadsheet" | "presentation" | "text" | "executable" | "sidebar" | "file"
    property string iconName: ""
    property string filePath: ""
    property bool isDir: false
    property bool isSymLink: false
    property real iconSize: 44.0
    property color tintColor: "transparent"
    property bool pooled: false

    implicitWidth: iconSize
    implicitHeight: iconSize
    width: iconSize
    height: iconSize

    readonly property bool showRealThumb: !isDir && (iconKind === "image" || iconKind === "pdf" || iconKind === "video") && filePath.length > 0 && iconSize >= 28

    Rectangle {
        id: thumbFrame
        anchors.centerIn: parent
        width: root.iconSize
        height: root.iconSize
        radius: Math.max(4, Math.round(root.iconSize * 0.12))
        visible: !root.pooled && root.showRealThumb && thumbImg.status === Image.Ready &&
                 thumbImg.implicitWidth > 0 && thumbImg.implicitHeight > 0
        color: Qt.rgba(0, 0, 0, 0.18)
        border.color: Qt.rgba(1, 1, 1, 0.14)
        border.width: 1
        clip: true

        Image {
            id: thumbImg
            anchors.fill: parent
            anchors.margins: 1
            readonly property real dpr: Math.max(1.0, Screen.devicePixelRatio || 1.0)
            sourceSize.width: Math.max(32, Math.ceil(root.iconSize * dpr))
            sourceSize.height: Math.max(32, Math.ceil(root.iconSize * dpr))
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: false
            source: (!root.pooled && root.showRealThumb) ? ("image://thumb/" + encodeURIComponent(root.filePath)) : ""
        }
    }

    readonly property string resolvedSvgPath: {
        if (root.iconName && root.iconName.indexOf("/") >= 0) {
            return root.iconName;
        }
        if (root.isDir || root.iconKind === "folder") {
            return "folders/folder";
        }
        switch (root.iconKind) {
        case "image":        return "filetypes/image";
        case "video":        return "filetypes/video";
        case "audio":        return "filetypes/audio";
        case "pdf":          return "filetypes/pdf";
        case "archive":      return "filetypes/archive";
        case "spreadsheet":  return "filetypes/spreadsheet";
        case "presentation": return "filetypes/presentation";
        case "text":         return "filetypes/text";
        case "code":         return "filetypes/code";
        case "executable":   return "filetypes/executable";
        default:             return "filetypes/file";
        }
    }

    readonly property bool isMonochromeUi: resolvedSvgPath.startsWith("sidebar/") ||
                                           resolvedSvgPath.startsWith("toolbar/") ||
                                           resolvedSvgPath.startsWith("actions/")

    Image {
        id: svgIcon
        anchors.centerIn: parent
        width: root.iconSize
        height: root.iconSize
        readonly property real dpr: Math.max(1.0, Screen.devicePixelRatio || 1.0)
        sourceSize.width: Math.max(24, Math.ceil(root.iconSize * dpr))
        sourceSize.height: Math.max(24, Math.ceil(root.iconSize * dpr))
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: false
        source: (!root.pooled && !thumbFrame.visible && root.resolvedSvgPath.length > 0)
                ? ("image://fileicon/" + root.resolvedSvgPath +
                   ((root.isMonochromeUi && root.tintColor.a > 0)
                    ? ("?tint=" + encodeURIComponent(root.tintColor.toString()))
                    : ""))
                : ""
        visible: !root.pooled && !thumbFrame.visible
    }

    Image {
        id: symlinkBadge
        visible: !root.pooled && root.isSymLink && root.iconSize >= 16
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: Math.max(10, Math.round(root.iconSize * 0.34))
        height: width
        sourceSize.width: Math.max(20, width * 2)
        sourceSize.height: Math.max(20, width * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true
        source: visible ? "image://fileicon/filetypes/symlink-badge" : ""
    }
}
