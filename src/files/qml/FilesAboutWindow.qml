// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FilesAboutWindow.qml — Thin wrapper around shared TinexusAboutWindow.
// Preserves Files-specific copy and objectName contracts used by tests.
// ============================================================================
import QtQuick
import "../../common/qml"

TinexusAboutWindow {
    required property var appWin
    appName: "Tinexus Files"
    appIcon: "tinexus-files"
    appVersion: (typeof bridge !== "undefined" && bridge) ? bridge.appVersion : "0.1.0"
    appDescription: "Simple, safe file manager for Tinexus OS."
    appLicense: "GPL-2.0-or-later"
    copyrightText: "© 2026 Tinexus Contributors"
    isDark: appWin ? appWin.isDark : true
    accentIndex: (typeof bridge !== "undefined" && bridge) ? bridge.accentIndex : 0
    whatsNewGroups: (typeof bridge !== "undefined" && bridge && bridge.whatsNewEntries) ? bridge.whatsNewEntries : []
}
