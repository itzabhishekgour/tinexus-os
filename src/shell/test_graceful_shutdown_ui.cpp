// SPDX-License-Identifier: GPL-2.0-or-later
// Unit test for the shared graceful shutdown UI states in PowerConfirmationDialog.qml:
// closing spinner, blocked apps list with Switch to App / Cancel / Force, and zero
// unintended power invocations.
// SAFETY: Uses a pure mock bridge; NEVER invokes real shutdown, reboot, logout, or sleep.

#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QTimer>
#include <cstdio>

namespace {

void pump(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

QQuickItem* findButtonByLabel(QQuickItem* root, const QString& label) {
    if (!root || !root->isVisible()) return nullptr;
    if (QString::fromLatin1(root->metaObject()->className()).startsWith("QQuickText") &&
        root->property("text").toString() == label) {
        return root->parentItem();
    }
    for (QQuickItem* ch : root->childItems()) {
        if (auto* found = findButtonByLabel(ch, label)) return found;
    }
    return nullptr;
}

bool findTextContains(QQuickItem* root, const QString& needle) {
    if (!root || !root->isVisible()) return false;
    if (QString::fromLatin1(root->metaObject()->className()).startsWith("QQuickText") &&
        root->property("text").toString().contains(needle)) {
        return true;
    }
    for (QQuickItem* ch : root->childItems()) {
        if (findTextContains(ch, needle)) return true;
    }
    return false;
}

bool clickItem(QQuickWindow* win, QQuickItem* item) {
    if (!win || !item) return false;
    const QPointF center = item->mapToScene(QPointF(item->width() * 0.5, item->height() * 0.5));
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    pump(40);
    return true;
}

bool checkCase(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "Usage: test-graceful-shutdown-ui <repo-root>\n");
        return 2;
    }
    const QString repo = QString::fromUtf8(argv[1]);

    QQmlApplicationEngine engine;
    QQmlComponent mockComp(&engine);
    mockComp.setData(R"(
        import QtQuick
        QtObject {
            property bool darkMode: true
            property int accentIndex: 0
            property bool compositorBlurActive: true
            property bool reducedMotion: true
            property bool powerConfirmationOpen: false
            property bool rebootConfirmationOpen: false
            property bool powerMenuOpen: false
            property string pendingPowerAction: ""
            property string shutdownPhase: "idle"
            property string shutdownAction: "reboot"
            property var shutdownBlockers: []
            property int cancelCalls: 0
            property int forceCalls: 0
            property string focusedWindowId: ""
            function powerShutdown() {}
            function powerReboot() {}
            function powerLogout() {}
            function powerSleep() {}
            function powerLock() {}
            function requestShutdown() { pendingPowerAction = "shutdown"; powerMenuOpen = false; powerConfirmationOpen = true }
            function requestReboot() { pendingPowerAction = "reboot"; powerMenuOpen = false; powerConfirmationOpen = true }
            function requestLogout() { pendingPowerAction = "logout"; powerMenuOpen = false; powerConfirmationOpen = true }
            function requestSleep() { pendingPowerAction = "sleep"; powerMenuOpen = false; powerConfirmationOpen = true }
            function focusBlockerWindow(winId) { focusedWindowId = String(winId); shutdownPhase = "idle"; cancelCalls++ }
            function cancelPowerAction() { shutdownPhase = "idle"; cancelCalls++ }
            function forcePowerAction() { shutdownPhase = "executing"; forceCalls++ }
            function closeAllFlyouts() { powerConfirmationOpen = false; rebootConfirmationOpen = false; powerMenuOpen = false }
            function requestBlur(e, r) {}
            function jellyFrameTraceEnabled() { return false }
        }
    )", QUrl());
    QObject* mock = mockComp.create();
    if (!mock) {
        std::fprintf(stderr, "Mock error: %s\n", qPrintable(mockComp.errorString()));
        return 3;
    }
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), mock);

    QQuickWindow win;
    win.resize(900, 700);
    win.show();

    QQmlComponent dlgComp(&engine, QUrl::fromLocalFile(repo + QStringLiteral("/src/shell/qml/PowerConfirmationDialog.qml")));
    if (dlgComp.isError()) {
        std::fprintf(stderr, "Dialog error: %s\n", qPrintable(dlgComp.errorString()));
        return 4;
    }
    auto* dlg = qobject_cast<QQuickItem*>(dlgComp.create(engine.rootContext()));
    if (!dlg) return 5;
    dlg->setParentItem(win.contentItem());

    bool ok = true;

    // 1. Alt+F4 power menu includes Log Out
    mock->setProperty("powerMenuOpen", true);
    pump(50);
    ok &= checkCase("Alt+F4 menu shows Log Out", findButtonByLabel(dlg, QStringLiteral("Log Out")) != nullptr);
    mock->setProperty("powerMenuOpen", false);
    pump(30);

    // 2. Closing phase displays progress text and Cancel button
    mock->setProperty("shutdownAction", QStringLiteral("reboot"));
    mock->setProperty("shutdownPhase", QStringLiteral("closing"));
    pump(60);
    ok &= checkCase("Closing phase title visible", findTextContains(dlg, QStringLiteral("Closing Open Applications")));
    QQuickItem* closingCancel = findButtonByLabel(dlg, QStringLiteral("Cancel"));
    ok &= checkCase("Closing phase Cancel button visible", closingCancel != nullptr);
    ok &= checkCase("Closing phase Cancel button triggers cancelPowerAction",
                    clickItem(&win, closingCancel) && mock->property("cancelCalls").toInt() == 1 &&
                    mock->property("forceCalls").toInt() == 0);

    // 3. Blocked phase lists blocking app with Switch to App, Cancel, Force Restart
    QVariantList blockers;
    QVariantMap b;
    b[QStringLiteral("windowId")] = QStringLiteral("4242");
    b[QStringLiteral("appId")] = QStringLiteral("tinexus-edit");
    b[QStringLiteral("appName")] = QStringLiteral("Text Editor");
    b[QStringLiteral("title")] = QStringLiteral("notes.txt — Unsaved");
    b[QStringLiteral("iconName")] = QStringLiteral("tinexus-edit");
    blockers.append(b);
    mock->setProperty("shutdownBlockers", blockers);
    mock->setProperty("shutdownAction", QStringLiteral("reboot"));
    mock->setProperty("shutdownPhase", QStringLiteral("blocked"));
    pump(80);

    ok &= checkCase("Blocked phase title visible",
                    findTextContains(dlg, QStringLiteral("Applications Are Preventing Restart")));
    ok &= checkCase("Blocked phase lists Text Editor",
                    findTextContains(dlg, QStringLiteral("Text Editor")));
    ok &= checkCase("Blocked phase lists window title",
                    findTextContains(dlg, QStringLiteral("notes.txt")));
    QQuickItem* switchBtn = findButtonByLabel(dlg, QStringLiteral("Switch to App"));
    QQuickItem* cancelBtn = findButtonByLabel(dlg, QStringLiteral("Cancel"));
    QQuickItem* forceBtn = findButtonByLabel(dlg, QStringLiteral("Force Restart"));
    ok &= checkCase("Blocked phase buttons visible", switchBtn && cancelBtn && forceBtn);

    // Cancel leaves forceCalls == 0
    ok &= checkCase("Blocked Cancel triggers cancelPowerAction without force",
                    clickItem(&win, cancelBtn) &&
                    mock->property("cancelCalls").toInt() == 2 &&
                    mock->property("forceCalls").toInt() == 0);

    // Re-open blocked and click Switch to App
    mock->setProperty("shutdownPhase", QStringLiteral("blocked"));
    pump(60);
    switchBtn = findButtonByLabel(dlg, QStringLiteral("Switch to App"));
    ok &= checkCase("Switch to App passes exact windowId",
                    clickItem(&win, switchBtn) &&
                    mock->property("focusedWindowId").toString() == QStringLiteral("4242") &&
                    mock->property("forceCalls").toInt() == 0);

    // Re-open blocked and click Force Restart
    mock->setProperty("shutdownPhase", QStringLiteral("blocked"));
    pump(60);
    forceBtn = findButtonByLabel(dlg, QStringLiteral("Force Restart"));
    ok &= checkCase("Force Restart triggers forcePowerAction",
                    clickItem(&win, forceBtn) &&
                    mock->property("forceCalls").toInt() == 1 &&
                    mock->property("shutdownPhase").toString() == QStringLiteral("executing"));

    return ok ? 0 : 1;
}
