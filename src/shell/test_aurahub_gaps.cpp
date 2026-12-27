// SPDX-License-Identifier: GPL-2.0-or-later
// Regression test for Aura Hub gap click-to-dismiss & per-tile blur metadata (no outer backdrop layer)
#include <QGuiApplication>
#include <QEventLoop>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QTimer>
#include <cstdio>

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    const QString repo = QString::fromUtf8(argv[1]);

    QQmlApplicationEngine engine;
    QQmlComponent mockComp(&engine);
    mockComp.setData(R"(
        import QtQuick
        QtObject {
            property bool darkMode: true
            property int accentIndex: 2
            property bool reducedMotion: true
            property bool compositorBlurActive: true
            property bool logoMenuOpen: false
            property bool appMenuOpen: false
            property bool appGridOpen: false
            property bool calendarOpen: false
            property bool notificationsOpen: false
            property bool volumeFlyoutOpen: false
            property bool brightnessFlyoutOpen: false
            property bool wifiFlyoutOpen: false
            property bool auraHubOpen: true
            property bool clipboardHistoryOpen: false
            property bool powerConfirmationOpen: false
            property bool powerMenuOpen: false
            property bool aptUpdateOpen: false
            property bool notchExpanded: false
            property bool activeSpaceFullscreen: false
            property bool fullscreenBarPeeking: false
            property bool toastVisible: false
            property bool wifiEnabled: true
            property bool wifiConnected: false
            property string connectedSsid: ""
            property bool bluetoothEnabled: false
            property bool bluetoothAvailable: false
            property bool energySaverEnabled: false
            property int brightness: 50
            property int volume: 50
            property bool soundMuted: false
            property string currentTime: "12:00 PM"
            property string currentDate: "Sun, Dec 27"
            property string logoUrl: ""
            property string activeAppName: ""
            property string activeWindowTitle: ""
            property int activeWorkspaceId: 1
            property string activeSpaceLabel: "Desktop 1"
            property int batteryPercent: 100
            property bool batteryCharging: true
            property int batteryPctMode: 2
            property bool networkConnected: false
            property bool ethernetConnected: false
            property string activeNetworkType: ""
            property int networkBars: 0
            property int unreadNotifications: 0
            property int closeAllCount: 0
            property int wifiToggleCount: 0
            function closeAllFlyouts() { closeAllCount++; auraHubOpen = false; }
            function setWifiEnabled(v) { wifiToggleCount++; wifiEnabled = v; }
            function syncOverlayGeometry() {}
            function requestBlur(e, r) {}
        }
    )", QUrl());
    QObject* mock = mockComp.create();
    if (!mock) return 3;
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), mock);

    QQmlComponent shellComp(&engine, QUrl::fromLocalFile(repo + QStringLiteral("/src/shell/qml/DesktopShellWindow.qml")));
    if (shellComp.isError()) {
        std::printf("SHELL ERR: %s\n", qPrintable(shellComp.errorString()));
        return 4;
    }
    auto* win = qobject_cast<QQuickWindow*>(shellComp.create(engine.rootContext()));
    if (!win) return 5;
    win->resize(1280, 720);
    win->show();

    auto pump = [](int ms) {
        QEventLoop l;
        QTimer::singleShot(ms, &l, &QEventLoop::quit);
        l.exec();
    };
    pump(320);

    int fails = 0;
    auto check = [&](bool ok, const char* msg) {
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", msg);
        if (!ok) ++fails;
    };

    auto* hub = win->findChild<QQuickItem*>(QStringLiteral("auraHubFlyout"));
    check(hub != nullptr, "auraHubFlyout loaded");
    if (!hub) return 1;

    check(hub->property("perTileBlur").toBool(), "auraHubFlyout has perTileBlur == true");
    const double pad = hub->property("shadowPad").toDouble();
    const double tileW = hub->property("tileW").toDouble();
    const double tileH = hub->property("tileH").toDouble();
    const double gap = hub->property("tileGap").toDouble();

    // Count direct jellyBlurTile descendants (must be exactly 5: 4 tiles + 1 sliders card)
    int tileCount = 0;
    std::function<void(QQuickItem*)> walk = [&](QQuickItem* n) {
        if (!n) return;
        if (n->property("jellyBlurTile").toBool()) {
            ++tileCount;
            return;
        }
        for (QQuickItem* c : n->childItems()) walk(c);
    };
    walk(hub);
    check(tileCount == 5, "auraHubFlyout exposes exactly 5 jellyBlurTile items (no outer blur panel)");

    // Ensure no AuraHub outer card Rectangle has opaque/translucent fill behind tiles
    QQuickItem* cardsRoot = nullptr;
    for (QQuickItem* c : hub->childItems()) {
        if (c->width() == 288 && c->height() == 196) { cardsRoot = c; break; }
    }
    check(cardsRoot != nullptr && QString::fromLatin1(cardsRoot->metaObject()->className()).contains(QStringLiteral("QQuickItem")),
          "cardsRoot is pure transparent QQuickItem (no Rectangle fill)");

    // 1. Click inside horizontal gap between Row 1 tiles -> MUST close AuraHub via backdrop!
    mock->setProperty("closeAllCount", 0);
    mock->setProperty("auraHubOpen", true);
    pump(60);
    const QPointF gap1 = hub->mapToScene(QPointF(pad + tileW + gap * 0.5, pad + tileH * 0.5));
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, gap1.toPoint());
    pump(40);
    check(mock->property("closeAllCount").toInt() == 1 && !mock->property("auraHubOpen").toBool(),
          "Click in horizontal gap between Wi-Fi and Bluetooth closes Aura Hub");

    // 2. Click inside vertical gap between Row 2 and Sliders card -> MUST close AuraHub!
    mock->setProperty("closeAllCount", 0);
    mock->setProperty("auraHubOpen", true);
    pump(320);
    hub = win->findChild<QQuickItem*>(QStringLiteral("auraHubFlyout"));
    check(hub != nullptr, "auraHubFlyout re-loaded cleanly");
    if (!hub) return 1;
    const QPointF gap2 = hub->mapToScene(QPointF(pad + 144.0, pad + tileH * 2 + gap + gap * 0.5));
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, gap2.toPoint());
    pump(40);
    check(mock->property("closeAllCount").toInt() == 1 && !mock->property("auraHubOpen").toBool(),
          "Click in vertical gap above Sliders card closes Aura Hub");

    // 3. Click inside Wi-Fi tile -> MUST toggle Wi-Fi and NOT close AuraHub!
    mock->setProperty("closeAllCount", 0);
    mock->setProperty("wifiToggleCount", 0);
    mock->setProperty("auraHubOpen", true);
    pump(320);
    hub = win->findChild<QQuickItem*>(QStringLiteral("auraHubFlyout"));
    check(hub != nullptr, "auraHubFlyout re-loaded cleanly for tile click");
    if (!hub) return 1;
    const QPointF tilePt = hub->mapToScene(QPointF(pad + tileW * 0.5, pad + tileH * 0.5));
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, tilePt.toPoint());
    pump(40);
    check(mock->property("wifiToggleCount").toInt() == 1 && mock->property("closeAllCount").toInt() == 0 && mock->property("auraHubOpen").toBool(),
          "Click inside Wi-Fi tile toggles Wi-Fi and keeps Aura Hub open");

    return fails == 0 ? 0 : 1;
}
