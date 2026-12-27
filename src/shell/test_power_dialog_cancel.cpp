// SPDX-License-Identifier: GPL-2.0-or-later
// Permanent regression test for D-057: cancelling PowerConfirmationDialog at countdown=1
// must stop the timer, preserve the latched action, and never trigger any power call.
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

bool checkCase(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "Usage: test-power-dialog-cancel <repo-root>\n");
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
            property string pendingPowerAction: "reboot"
            property int shutdownCalls: 0
            property int rebootCalls: 0
            property int logoutCalls: 0
            property int sleepCalls: 0
            property int closeAllCalls: 0
            function powerShutdown() { shutdownCalls++ }
            function powerReboot() { rebootCalls++ }
            function powerLogout() { logoutCalls++ }
            function powerSleep() { sleepCalls++ }
            function powerLock() {}
            function requestShutdown() { pendingPowerAction = "shutdown"; powerMenuOpen = false; powerConfirmationOpen = true }
            function requestReboot() { pendingPowerAction = "reboot"; powerMenuOpen = false; powerConfirmationOpen = true }
            function requestSleep() { pendingPowerAction = "sleep"; powerMenuOpen = false; powerConfirmationOpen = true }
            function closeAllFlyouts() {
                closeAllCalls++
                powerConfirmationOpen = false
                rebootConfirmationOpen = false
                powerMenuOpen = false
            }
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
    win.resize(800, 600);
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

    // Case 1: Cancel Reboot at countdown=1 — timer stops, pendingAct stays "reboot", 0 power calls.
    mock->setProperty("pendingPowerAction", QStringLiteral("reboot"));
    mock->setProperty("rebootConfirmationOpen", true);
    mock->setProperty("powerConfirmationOpen", true);
    pump(60);
    dlg->setProperty("countdown", 1);
    QQuickItem* cancelBtn = findButtonByLabel(dlg, QStringLiteral("Cancel"));
    ok &= checkCase("Found Cancel button", cancelBtn != nullptr);
    const int closeBefore1 = mock->property("closeAllCalls").toInt();
    if (cancelBtn) {
        QTest::mouseClick(&win, Qt::LeftButton, Qt::NoModifier,
                          cancelBtn->mapToScene(QPointF(cancelBtn->width() * 0.5, cancelBtn->height() * 0.5)).toPoint());
    }
    pump(1300); // wait past the 1s timer interval
    ok &= checkCase("Cancel Reboot click dismissed dialog",
                    mock->property("closeAllCalls").toInt() == closeBefore1 + 1);
    ok &= checkCase("Cancel Reboot at countdown=1 calls zero power actions",
                    mock->property("shutdownCalls").toInt() == 0 &&
                    mock->property("rebootCalls").toInt() == 0 &&
                    mock->property("logoutCalls").toInt() == 0 &&
                    mock->property("sleepCalls").toInt() == 0);
    ok &= checkCase("Cancel Reboot preserves latched action (does not revert to shutdown)",
                    dlg->property("pendingAct").toString() == QStringLiteral("reboot"));

    // Case 2: Cancel Logout at countdown=1 — 0 power calls.
    mock->setProperty("rebootConfirmationOpen", false);
    mock->setProperty("pendingPowerAction", QStringLiteral("logout"));
    mock->setProperty("powerConfirmationOpen", true);
    pump(60);
    dlg->setProperty("countdown", 1);
    cancelBtn = findButtonByLabel(dlg, QStringLiteral("Cancel"));
    const int closeBefore2 = mock->property("closeAllCalls").toInt();
    if (cancelBtn) {
        QTest::mouseClick(&win, Qt::LeftButton, Qt::NoModifier,
                          cancelBtn->mapToScene(QPointF(cancelBtn->width() * 0.5, cancelBtn->height() * 0.5)).toPoint());
    }
    pump(1300);
    ok &= checkCase("Cancel Logout click dismissed dialog",
                    mock->property("closeAllCalls").toInt() == closeBefore2 + 1);
    ok &= checkCase("Cancel Logout at countdown=1 calls zero power actions",
                    mock->property("shutdownCalls").toInt() == 0 &&
                    mock->property("rebootCalls").toInt() == 0 &&
                    mock->property("logoutCalls").toInt() == 0 &&
                    mock->property("sleepCalls").toInt() == 0);
    ok &= checkCase("Cancel Logout preserves latched action",
                    dlg->property("pendingAct").toString() == QStringLiteral("logout"));

    delete dlg;
    delete mock;
    return ok ? 0 : 1;
}
