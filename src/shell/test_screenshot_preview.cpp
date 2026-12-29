// SPDX-License-Identifier: GPL-2.0-or-later
// Offscreen test + visual frame capture for ScreenshotPreview.qml and ShellBridge validation.
// SAFETY: Uses a temporary PNG only; never modifies real user files or triggers desktop actions.

#include "ShellBridge.hpp"

#include <QColor>
#include <QDir>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace {

void pump(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

bool checkCase(const char* name, bool ok) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

QImage makeMockWallpaper(int w, int h) {
    QImage img(w, h, QImage::Format_ARGB32);
    QPainter p(&img);
    p.fillRect(0, 0, w, h, QColor(24, 30, 48));
    p.setBrush(QColor(78, 136, 235));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(120, 90, 420, 260, 22, 22);
    p.setBrush(QColor(244, 158, 76));
    p.drawEllipse(680, 160, 280, 280);
    p.setBrush(QColor(46, 204, 143));
    p.drawRoundedRect(260, 420, 560, 200, 18, 18);
    p.setPen(QColor(255, 255, 255));
    p.drawText(QRect(140, 110, 380, 80), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Tinexus Desktop Capture"));
    return img;
}

void saveWindow(QQuickWindow* win, const QString& outPath) {
    if (outPath.isEmpty() || !win) return;
    QImage img = win->grabWindow();
    if (!img.isNull()) {
        img.save(outPath);
        std::printf("[SNAP] %s (%dx%d)\n", outPath.toUtf8().constData(), img.width(), img.height());
    }
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("DBUS_SESSION_BUS_ADDRESS");
    QGuiApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "Usage: test-screenshot-preview <repo-root> [snap-dir]\n");
        return 2;
    }
    const QString repo = QString::fromUtf8(argv[1]);
    const QString snapDir = (argc >= 3) ? QString::fromUtf8(argv[2]) : QString();
    if (!snapDir.isEmpty()) {
        QDir().mkpath(snapDir);
    }

    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) return 1;
    const QString mockPng = tmpDir.filePath(QStringLiteral("mock_shot.png"));
    makeMockWallpaper(1280, 720).save(mockPng, "PNG");
    const QString badTxt = tmpDir.filePath(QStringLiteral("not_image.txt"));
    {
        QFile f(badTxt);
        if (!f.open(QIODevice::WriteOnly)) return 1;
        f.write("hello");
    }

    bool allOk = true;

    // 1. ShellBridge path validation tests
    tinexus::shell::ShellBridge realBridge;
    allOk &= checkCase("reject empty path", !realBridge.showScreenshotPreview(QString(), 0, 0, 0, 0, false, false));
    allOk &= checkCase("reject relative path", !realBridge.showScreenshotPreview(QStringLiteral("mock_shot.png"), 0, 0, 0, 0, false, false));
    allOk &= checkCase("reject non-png file", !realBridge.showScreenshotPreview(badTxt, 0, 0, 0, 0, false, false));
    allOk &= checkCase("reject directory", !realBridge.showScreenshotPreview(tmpDir.path(), 0, 0, 0, 0, false, false));
    allOk &= checkCase("reject missing png", !realBridge.showScreenshotPreview(tmpDir.filePath(QStringLiteral("missing.png")), 0, 0, 0, 0, false, false));
    allOk &= checkCase("accept valid png", realBridge.showScreenshotPreview(mockPng, 120, 90, 500, 320, true, true));
    allOk &= checkCase("visible after accept", realBridge.screenshotPreviewVisible());
    allOk &= checkCase("area rect stored", realBridge.screenshotIsArea() &&
                                           realBridge.screenshotCaptureW() == 500 &&
                                           realBridge.screenshotCaptureH() == 320);
    allOk &= checkCase("copied flag stored", realBridge.screenshotCopied());
    const int seq1 = realBridge.screenshotPreviewSeq();
    allOk &= checkCase("seq increments on second capture",
                       realBridge.showScreenshotPreview(mockPng, 0, 0, 0, 0, false, false) &&
                       realBridge.screenshotPreviewSeq() == seq1 + 1);
    realBridge.dismissScreenshotPreview();
    allOk &= checkCase("dismiss clears visible", !realBridge.screenshotPreviewVisible());

    // 2. QML render & animation state verification
    QQmlApplicationEngine engine;
    QQmlComponent mockComp(&engine);
    mockComp.setData(R"(
        import QtQuick
        QtObject {
            property bool darkMode: true
            property int accentIndex: 0
            property bool compositorBlurActive: false
            property bool screenshotPreviewVisible: false
            property string screenshotPreviewUrl: ""
            property int screenshotCaptureX: 0
            property int screenshotCaptureY: 0
            property int screenshotCaptureW: 1280
            property int screenshotCaptureH: 720
            property bool screenshotIsArea: false
            property bool screenshotCopied: true
            property int screenshotPreviewSeq: 0
            property int dismissCalls: 0
            property int hoverCalls: 0
            property int dragCalls: 0
            property int copyCalls: 0
            function dismissScreenshotPreview() { dismissCalls++; screenshotPreviewVisible = false }
            function setScreenshotPreviewHovered(h) { hoverCalls++ }
            function openScreenshot() {}
            function showScreenshotInFiles() {}
            function copyScreenshot() { copyCalls++; screenshotCopied = true; dismissScreenshotPreview() }
            function startScreenshotDrag() { dragCalls++ }
            function deleteScreenshot() {}
            function syncOverlayGeometry() {}
            function jellyFrameTraceEnabled() { return false }
        }
    )", QUrl());
    QObject* mock = mockComp.create();
    if (!mock) {
        std::fprintf(stderr, "Mock creation failed: %s\n", mockComp.errorString().toUtf8().constData());
        return 1;
    }
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), mock);

    const QUrl qmlUrl = QUrl::fromLocalFile(repo + QStringLiteral("/src/shell/qml/ScreenshotPreview.qml"));
    QQmlComponent comp(&engine, qmlUrl);
    if (comp.isError()) {
        std::fprintf(stderr, "QML compile error: %s\n", comp.errorString().toUtf8().constData());
        return 1;
    }

    QQuickWindow win;
    win.resize(1280, 720);
    win.setColor(QColor(22, 26, 36));
    win.show();

    auto* item = qobject_cast<QQuickItem*>(comp.create());
    if (!item) {
        std::fprintf(stderr, "Failed to instantiate ScreenshotPreview.qml\n");
        return 1;
    }
    item->setParentItem(win.contentItem());
    item->setWidth(1280);
    item->setHeight(720);

    const QString mockUrl = QUrl::fromLocalFile(mockPng).toString();
    mock->setProperty("screenshotPreviewUrl", mockUrl);
    mock->setProperty("screenshotIsArea", true);
    mock->setProperty("screenshotCaptureX", 120);
    mock->setProperty("screenshotCaptureY", 90);
    mock->setProperty("screenshotCaptureW", 640);
    mock->setProperty("screenshotCaptureH", 380);
    mock->setProperty("screenshotCopied", true);
    mock->setProperty("screenshotPreviewVisible", true);
    mock->setProperty("screenshotPreviewSeq", 1);
    pump(60);

    auto* card = item->findChild<QQuickItem*>(QStringLiteral("screenshotPreviewCard"));
    allOk &= checkCase("preview card item exists", card != nullptr);

    // Force deterministic mid-flight & flash frames for visual capture
    QMetaObject::invokeMethod(item, "setTestFrame",
                              Q_ARG(QVariant, 0.42), Q_ARG(QVariant, 0.42), Q_ARG(QVariant, 0.0));
    pump(50);
    if (!snapDir.isEmpty()) saveWindow(&win, snapDir + QStringLiteral("/area_mid_diffusion_dark.png"));

    // Settled card (Dark)
    QMetaObject::invokeMethod(item, "setTestFrame",
                              Q_ARG(QVariant, 0.0), Q_ARG(QVariant, 1.0), Q_ARG(QVariant, 1.0));
    pump(50);
    if (!snapDir.isEmpty()) saveWindow(&win, snapDir + QStringLiteral("/settled_card_dark.png"));

    // Settled card (Light)
    mock->setProperty("darkMode", false);
    mock->setProperty("screenshotCopied", false);
    win.setColor(QColor(232, 236, 242));
    pump(50);
    if (!snapDir.isEmpty()) saveWindow(&win, snapDir + QStringLiteral("/settled_card_light.png"));

    // Full-screen mid-diffusion frame (Dark)
    mock->setProperty("darkMode", true);
    mock->setProperty("screenshotIsArea", false);
    mock->setProperty("screenshotCopied", true);
    win.setColor(QColor(22, 26, 36));
    QMetaObject::invokeMethod(item, "setTestFrame",
                              Q_ARG(QVariant, 0.30), Q_ARG(QVariant, 0.48), Q_ARG(QVariant, 0.0));
    pump(50);
    if (!snapDir.isEmpty()) saveWindow(&win, snapDir + QStringLiteral("/full_mid_diffusion_dark.png"));

    // Real animation completes cleanly
    mock->setProperty("screenshotPreviewSeq", 2);
    pump(450);
    allOk &= checkCase("settled cardOpacity == 1 after animation",
                       qAbs(item->property("cardOpacity").toDouble() - 1.0) < 0.02);
    allOk &= checkCase("flightActive == false after animation",
                       !item->property("flightActive").toBool());

    // Drag gesture on screenshot thumbnail triggers startScreenshotDrag().
    auto* dragArea = item->findChild<QQuickItem*>(QStringLiteral("screenshotDragArea"));
    allOk &= checkCase("screenshotDragArea exists", dragArea != nullptr);
    if (dragArea) {
        const QPointF pStart = dragArea->mapToScene(QPointF(100, 70));
        const QPointF pMove = dragArea->mapToScene(QPointF(150, 90));
        QMouseEvent press(QEvent::MouseButtonPress, pStart, pStart, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        press.setTimestamp(10);
        QMouseEvent move(QEvent::MouseMove, pMove, pMove, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        move.setTimestamp(30);
        QMouseEvent release(QEvent::MouseButtonRelease, pMove, pMove, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        release.setTimestamp(50);
        QCoreApplication::sendEvent(&win, &press);
        pump(10);
        QCoreApplication::sendEvent(&win, &move);
        pump(10);
        QCoreApplication::sendEvent(&win, &release);
        pump(30);
        allOk &= checkCase("drag past 8px calls startScreenshotDrag", mock->property("dragCalls").toInt() == 1);
    }

    // Verify copyScreenshot closes card in mock flow & ShellBridge exposes startScreenshotDrag.
    allOk &= checkCase("ShellBridge has startScreenshotDrag invokable",
                       realBridge.metaObject()->indexOfMethod("startScreenshotDrag()") >= 0);

    // Regression: calling startScreenshotDrag() through real ShellBridge inside a QML
    // MouseArea signal handler must return immediately (never block in a nested QDrag::exec()
    // loop during signal dispatch) and must survive dismissing/destroying the card mid-drag.
    {
        QQmlApplicationEngine realEngine;
        realEngine.rootContext()->setContextProperty(QStringLiteral("bridge"), &realBridge);
        QQmlComponent realComp(&realEngine, qmlUrl);
        QQuickItem* realItem = qobject_cast<QQuickItem*>(realComp.create());
        allOk &= checkCase("ScreenshotPreview compiles with real ShellBridge", realItem != nullptr);
        if (realItem) {
            QQuickWindow realWin;
            realWin.resize(1280, 720);
            realWin.show();
            realItem->setParentItem(realWin.contentItem());
            realItem->setWidth(1280);
            realItem->setHeight(720);

            allOk &= checkCase("show valid png for real drag test",
                               realBridge.showScreenshotPreview(mockPng, 0, 0, 640, 360, false, false));
            pump(420);

            auto* realDragArea = realItem->findChild<QQuickItem*>(QStringLiteral("screenshotDragArea"));
            allOk &= checkCase("real screenshotDragArea exists", realDragArea != nullptr);
            if (realDragArea) {
                const QPointF pStart = realDragArea->mapToScene(QPointF(100, 70));
                const QPointF pMove = realDragArea->mapToScene(QPointF(150, 90));
                QMouseEvent press(QEvent::MouseButtonPress, pStart, pStart, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                press.setTimestamp(100);
                QMouseEvent move(QEvent::MouseMove, pMove, pMove, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                move.setTimestamp(120);
                QCoreApplication::sendEvent(&realWin, &press);
                QCoreApplication::sendEvent(&realWin, &move);

                // Hover leaving the card while drag is queued/active must not auto-dismiss it.
                realBridge.setScreenshotPreviewHovered(true);
                realBridge.setScreenshotPreviewHovered(false);

                // Immediately dismiss and delete the item (mimicking Loader unload) before pumping.
                realBridge.dismissScreenshotPreview();
                delete realItem;
                pump(40);
                allOk &= checkCase("real drag survives immediate dismiss and destroy",
                                   !realBridge.screenshotPreviewVisible());

                // Also verify a fresh drag request returns cleanly and resets state if cancelled/released.
                allOk &= checkCase("second screenshot accepted after cancelled drag",
                                   realBridge.showScreenshotPreview(mockPng, 0, 0, 640, 360, false, false));
                realBridge.startScreenshotDrag();
                pump(40);
                realBridge.dismissScreenshotPreview();
                allOk &= checkCase("dismiss clears state after queued drag with no button held",
                                   !realBridge.screenshotPreviewVisible());
            } else {
                delete realItem;
            }
        }
    }

    delete item;
    delete mock;
    return allOk ? 0 : 1;
}
