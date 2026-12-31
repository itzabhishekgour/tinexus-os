// SPDX-License-Identifier: GPL-2.0-or-later
#include "AboutBridge.hpp"
#include <common/RuntimePaths.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#ifdef HAVE_QT_TEST
#include <QtTest/QTest>
#endif
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <cassert>
#include <functional>
#include <iostream>
#include <unistd.h>

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
        qputenv("QSG_RHI_BACKEND", "software");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("tinexus-about-test"));

    tinexus::about::AboutBridge bridge;

    // Fast fields must be ready immediately (before first frame / event loop),
    // with no "Unknown" flash. Only Graphics and Virtualization may show "Detecting…".
    assert(!bridge.isLoading());
    assert(bridge.osTitle() != QStringLiteral("Unknown"));
    assert(bridge.releaseVersion() != QStringLiteral("Unknown"));
    assert(bridge.deviceHostname() != QStringLiteral("Unknown"));
    assert(bridge.kernelVersion() != QStringLiteral("Unknown"));
    assert(bridge.cpuModel() != QStringLiteral("Unknown"));
    assert(bridge.memInfo() != QStringLiteral("Unknown"));
    assert(bridge.storageSummary() != QStringLiteral("Unknown"));
    assert(bridge.activeServicesCount() >= 0);

    // Wait for async slow probes (Graphics cache miss / Virtualization) to settle
    QElapsedTimer timer;
    timer.start();
    while ((bridge.isRefreshing() ||
            bridge.graphicsInfo() == QStringLiteral("Detecting\u2026") ||
            bridge.virtualization() == QStringLiteral("Detecting\u2026")) &&
           timer.elapsed() < 10000) {
        app.processEvents();
        usleep(15000);
    }

    assert(!bridge.isRefreshing());
    assert(bridge.graphicsInfo() != QStringLiteral("Detecting\u2026"));
    assert(bridge.virtualization() != QStringLiteral("Detecting\u2026"));
    assert(!bridge.graphicsInfo().startsWith(QLatin1Char('{')));
    assert(!bridge.graphicsInfo().contains(QStringLiteral("\"component\"")));
    assert(!bridge.osTitle().isEmpty());
    assert(!bridge.releaseVersion().isEmpty());
    assert(!bridge.releaseSummary().isEmpty());
    assert(!bridge.deviceHostname().isEmpty());
    assert(!bridge.kernelVersion().isEmpty());
    assert(!bridge.windowingSystem().isEmpty());
    assert(!bridge.compositorInfo().isEmpty());
    assert(!bridge.cpuModel().isEmpty());
    assert(!bridge.memInfo().isEmpty());
    assert(!bridge.graphicsInfo().isEmpty());
    assert(!bridge.displayName().isEmpty());
    assert(!bridge.displayResolution().isEmpty());
    assert(!bridge.storageMount().isEmpty());
    assert(bridge.storageUsedPct() >= 0.0 && bridge.storageUsedPct() <= 1.0);
    assert(bridge.licenseSummary().contains(QStringLiteral("GPL-2.0-or-later")));

    // Verify zero stale/fake claims
    assert(!bridge.displayScale().contains(QStringLiteral("Native 1:1")));
    assert(!bridge.displayRefreshRate().contains(QStringLiteral("VSync")));
    assert(!bridge.displayResolution().contains(QStringLiteral("(Native)")));
    assert(!bridge.memInfo().contains(QStringLiteral(" GB")));
    assert(!bridge.storageSummary().contains(QStringLiteral(" GB")));

    std::cout << "[PASS] Real async probes verified:\n"
              << "  OS      : " << bridge.osTitle().toStdString() << "\n"
              << "  Release : " << bridge.releaseSummary().toStdString() << "\n"
              << "  Host    : " << bridge.deviceHostname().toStdString() << "\n"
              << "  Model   : " << bridge.hardwareModel().toStdString() << "\n"
              << "  Virt    : " << bridge.virtualization().toStdString() << "\n"
              << "  CPU     : " << bridge.cpuDisplayName().toStdString() << " (" << bridge.cpuTopologyText().toStdString() << ")\n"
              << "  Freq    : " << bridge.cpuFrequencyText().toStdString() << "\n"
              << "  Cache   : " << bridge.cpuCacheText().toStdString() << "\n"
              << "  Step    : " << bridge.cpuSteppingText().toStdString() << "\n"
              << "  Ucode   : " << bridge.cpuMicrocodeText().toStdString() << "\n"
              << "  Mem     : " << bridge.memInfo().toStdString() << "\n"
              << "  GPU     : " << bridge.graphicsInfo().toStdString() << "\n"
              << "  Display : " << bridge.displaySummary().toStdString() << " (" << bridge.displayName().toStdString() << ")\n"
              << "  Storage : " << bridge.storageSummary().toStdString() << " (" << bridge.storageDevice().toStdString() << ", " << bridge.storageFsType().toStdString() << ")\n"
              << "  Svcs    : " << bridge.activeServicesCount() << "/" << bridge.totalServicesCount() << " active\n";

    // Test copy actions write non-empty real text to clipboard
    bridge.copyVersionString();
    assert(QGuiApplication::clipboard()->text() == bridge.releaseSummary());
    bridge.copyProcessorDetails();
    assert(QGuiApplication::clipboard()->text().contains(bridge.cpuModel()));
    bridge.copyHardwareDetails();
    assert(QGuiApplication::clipboard()->text().contains(bridge.memInfo()));
    bridge.copyDisplayDetails();
    assert(QGuiApplication::clipboard()->text().contains(bridge.displayName()));
    bridge.copyStorageDetails();
    assert(QGuiApplication::clipboard()->text().contains(bridge.storageFsType()));
    bridge.copySystemReport();
    assert(QGuiApplication::clipboard()->text().contains(bridge.releaseSummary()));
    std::cout << "[PASS] All copy actions verified.\n";

    // Security check: openSupportLink must reject arbitrary/unlisted targets
    assert(!bridge.openSupportLink(QStringLiteral("file:///etc/passwd")));
    assert(!bridge.openSupportLink(QStringLiteral("https://example.invalid/phish")));
    assert(!bridge.openSupportLink(QStringLiteral("../CMakeLists.txt")));
    assert(!bridge.baseSystem().isEmpty());
    std::cout << "[PASS] Support link allowlist verified (Base: "
              << bridge.baseSystem().toStdString() << ").\n";

    // Load QML and exercise tabs & buttons
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("tinexus"), new tinexus::common::ui::AppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);
    QString qmlPath;
    const QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/about/qml/AboutWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../../src/about/qml/AboutWindow.qml"),
        QStringLiteral("src/about/qml/AboutWindow.qml"),
        QStringLiteral("/usr/share/tinexus/about/qml/AboutWindow.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }
    assert(!qmlPath.isEmpty());
    engine.load(QUrl::fromLocalFile(qmlPath));
    assert(!engine.rootObjects().isEmpty());

    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    assert(win != nullptr);
    win->show();

    auto settle = [&](int n = 12) {
        for (int i = 0; i < n; ++i) {
            app.processEvents();
            usleep(20000);
        }
    };
    settle(15);

    // Optional screenshot export for all 5 tabs in BOTH dark and light mode
    if (qEnvironmentVariableIsSet("TINEXUS_RENDER_ABOUT")) {
        const std::string outDir = tinexus::common::RuntimePaths::get_render_out_dir();
        assert(!outDir.empty());
        const char* tabNames[] = {"overview", "display", "storage", "services", "support"};
        for (int dark = 1; dark >= 0; --dark) {
            bridge.setThemeOverrideForTest(dark == 1);
            const std::string theme = dark ? "dark" : "light";
            for (int t = 0; t < 5; ++t) {
                win->setProperty("activeTab", t);
                settle(14);
                QImage img = win->grabWindow();
                assert(!img.isNull());
                const std::string path = outDir + "/about_" + tabNames[t] + "_" + theme + ".png";
                const bool saved = img.save(QString::fromStdString(path));
                assert(saved);
                (void)saved;
                std::cout << "[RENDER] Saved " << path << " (" << img.width() << "x" << img.height() << ")\n";
            }
        }
        win->setProperty("activeTab", 0);
        bridge.setThemeOverrideForTest(true);
        settle(6);
    }

    // Recursively search QQuickItem visual tree (handles Repeater/ScrollView/Window frames reliably)
    std::function<QQuickItem*(QQuickItem*, const QString&)> findVisualItem =
        [&](QQuickItem* node, const QString& objName) -> QQuickItem* {
            if (!node) return nullptr;
            if (node->objectName() == objName) return node;
            for (QQuickItem* ch : node->childItems()) {
                if (auto* found = findVisualItem(ch, objName)) return found;
            }
            return nullptr;
        };

    // Synthesize real mouse clicks via QTest on every tab & copy/refresh button
    auto clickItem = [&](QQuickItem* item) {
        assert(item != nullptr);
        const QPointF center = item->mapToScene(QPointF(item->width() * 0.5, item->height() * 0.5));
#ifdef HAVE_QT_TEST
        QTest::mouseMove(win, center.toPoint(), 5);
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, center.toPoint(), 10);
#else
        const QPointF globalPos = win->mapToGlobal(center.toPoint());
        QMouseEvent press(QEvent::MouseButtonPress, center, center, globalPos,
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, center, center, globalPos,
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(win, &press);
        QCoreApplication::sendEvent(win, &release);
#endif
        settle(4);
    };

    const QStringList tabObjs = {
        QStringLiteral("tabOverview"),
        QStringLiteral("tabDisplay"),
        QStringLiteral("tabStorage"),
        QStringLiteral("tabServices"),
        QStringLiteral("tabSupport")
    };
    auto* content = win->contentItem();
    assert(content != nullptr);

    // Click through all 5 tabs and assert activeTab updates
    for (int i = 0; i < tabObjs.size(); ++i) {
        auto* tab = findVisualItem(content, tabObjs[i]);
        assert(tab != nullptr);
        clickItem(tab);
        const int got = win->property("activeTab").toInt();
        if (got != i) {
            const QPointF c = tab->mapToScene(QPointF(tab->width() * 0.5, tab->height() * 0.5));
            std::cerr << "FAIL: clicked " << tabObjs[i].toStdString()
                      << " at (" << c.x() << "," << c.y() << ") size=("
                      << tab->width() << "x" << tab->height() << ")"
                      << " expected activeTab=" << i << " got=" << got << "\n";
        }
        assert(got == i);
    }

    // Click every copy and refresh button (scrolls Overview down when needed so real clicks hit viewport)
    struct BtnCheck { int tab; const char* name; const char* expectSubstr; double scrollY; };
    const BtnCheck checks[] = {
        {0, "copyVersionBtn", nullptr, 0.0},
        {0, "copyHardwareBtn", "Hardware Model", 0.0},
        {0, "copyReportBtn", "System Report", 0.0},
        {0, "copyProcessorBtn", "Topology", 420.0},
        {1, "copyDisplayBtn", "Display Scale", 0.0},
        {2, "copyStorageBtn", "Filesystem", 0.0},
        {3, "servicesRefreshBtn", nullptr, 0.0},
        {4, "supportCopyReportBtn", "Supervised Services", 0.0},
        {0, "aboutRefreshBtn", nullptr, 0.0},
    };
    auto* ovScroll = findVisualItem(content, QStringLiteral("overviewScroll"));
    for (const auto& c : checks) {
        clickItem(findVisualItem(content, tabObjs[c.tab]));
        if (c.tab == 0 && ovScroll) {
            if (QObject* flick = ovScroll->property("contentItem").value<QObject*>()) {
                flick->setProperty("contentY", c.scrollY);
                settle(4);
            }
        }
        if (c.expectSubstr) QGuiApplication::clipboard()->clear();
        auto* btn = findVisualItem(content, QString::fromLatin1(c.name));
        assert(btn != nullptr);
        clickItem(btn);
        if (c.expectSubstr) {
            const QString cb = QGuiApplication::clipboard()->text();
            assert(cb.contains(QString::fromLatin1(c.expectSubstr)));
        }
    }
    std::cout << "[PASS] Real mouse clicks verified on all 5 tabs and all copy/refresh buttons.\n";
    return 0;
}
