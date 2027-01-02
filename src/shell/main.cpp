// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// main.cpp — tinexus-shell (Qt6 / Layer-shell)
// ============================================================================
#include "ShellBridge.hpp"
#include "ShellFocusFilter.hpp"
#include "TinexusIconProvider.hpp"
#include "WindowThumbnailProvider.hpp"
#include <common/logger.hpp>
#include <common/OutputTelemetry.hpp>
#include <common/SingleInstance.hpp>
#include <common/DBusNames.hpp>
#include <ui_helpers/TinexusAppIconProvider.hpp>
#include <QtGui/QGuiApplication>
#include <QtGui/QFontDatabase>
#include <QtGui/QScreen>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QQuickItem>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <iostream>
#include <cmath>
#include <functional>
#include <mutex>

#include <QtCore/QEvent>
#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

int main(int argc, char* argv[]) {
    tinexus::log::set_component_name("shell");
    tinexus::log::info("tinexus-shell starting (Qt6)...");

    tinexus::common::SingleInstance single_instance("tinexus-shell");
    if (!single_instance.is_primary()) {
        tinexus::log::warn("[shell] Another instance of tinexus-shell is already running; exiting secondary instance.");
        return 0;
    }

    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    QGuiApplication app(argc, argv);
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    app.setApplicationName(QStringLiteral("tinexus-shell"));
    app.setDesktopFileName(tinexus::common::dbus::qapp_id::TopBar());

    // ── Enforce "Inter" System Typography ──────────────────────────────────────
    QStringList fontPaths = {
        QStringLiteral("/usr/share/fonts/truetype/inter/Inter-Regular.ttf"),
        QStringLiteral("/usr/share/fonts/truetype/inter/Inter-Bold.ttf"),
        QStringLiteral("assets/fonts/Inter-Regular.ttf"),
        QStringLiteral("assets/fonts/Inter-Bold.ttf")
    };
    for (const auto& fp : fontPaths) {
        if (QFileInfo::exists(fp)) {
            QFontDatabase::addApplicationFont(fp);
        }
    }
    QFont defaultFont(QStringLiteral("Inter"));
    defaultFont.setPixelSize(12);
    app.setFont(defaultFont);

    tinexus::shell::ShellBridge bridge;

    QQmlApplicationEngine engine;
    auto* shellIcons = new tinexus::shell::TinexusIconProvider();
    auto* appIcons = new tinexus::common::ui::AppIconProvider();
    auto* winThumbs = new tinexus::shell::WindowThumbnailProvider();
    bridge.setIconProviders(shellIcons, appIcons);
    bridge.setWindowThumbnailProvider(winThumbs);
    engine.addImageProvider(QStringLiteral("icon"), shellIcons);
    engine.addImageProvider(QStringLiteral("tinexus"), appIcons);
    engine.addImageProvider(QStringLiteral("windowthumb"), winThumbs);
    engine.rootContext()->setContextProperty(QStringLiteral("bridge"), &bridge);

    QString qmlPath;
    QStringList candidates = {
        QCoreApplication::applicationDirPath() + QStringLiteral("/qml/DesktopShellWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../src/shell/qml/DesktopShellWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../src/shell/qml/DesktopShellWindow.qml"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../../../src/shell/qml/DesktopShellWindow.qml"),
        QStringLiteral("src/shell/qml/DesktopShellWindow.qml"),
        QStringLiteral("/usr/share/tinexus/shell/qml/DesktopShellWindow.qml")
    };
    for (const auto& cand : candidates) {
        if (QFileInfo::exists(cand)) {
            qmlPath = cand;
            break;
        }
    }

    if (qmlPath.isEmpty()) {
        std::cerr << "FAIL: Could not locate DesktopShellWindow.qml" << std::endl;
        return 1;
    }

    engine.load(QUrl::fromLocalFile(qmlPath));
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "FAIL: Failed to load root QML object for shell" << std::endl;
        return 1;
    }

    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window) {
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
        auto* lsWin = LayerShellQt::Window::get(window);
        if (lsWin) {
            const QString prefPrimary = tinexus::shell::ShellBridge::readPrimaryOutputConnector();
            QScreen* primaryTarget = QGuiApplication::primaryScreen();
            if (!prefPrimary.isEmpty()) {
                for (QScreen* s : QGuiApplication::screens()) {
                    if (s && s->name() == prefPrimary) { primaryTarget = s; break; }
                }
            }
            if (primaryTarget) {
                window->setScreen(primaryTarget);
                lsWin->setScreen(primaryTarget);
                lsWin->setWantsToBeOnActiveScreen(false);
            }
            lsWin->setLayer(LayerShellQt::Window::LayerTop);
            lsWin->setAnchors(LayerShellQt::Window::Anchors::fromInt(LayerShellQt::Window::AnchorTop |
                                                                    LayerShellQt::Window::AnchorLeft |
                                                                    LayerShellQt::Window::AnchorRight));
            lsWin->setExclusiveZone(32);
            lsWin->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            lsWin->setScope(QStringLiteral("tinexus-shell"));
            std::cout << "[tinexus-shell] LayerShellQt configured: Layer=Top, ExclusiveZone=32, Scope=tinexus-shell" << std::endl;
        }
#else
        std::cout << "[tinexus-shell] LayerShellQt not linked — running in fallback QWindow mode" << std::endl;
#endif

        bridge.setShellWindow(window);

        // ── Dynamic input-region mask (Precise Compound Geometry) ───────────
        // The shell window dynamically expands up to 420px height when a flyout
        // opens. We construct an exact compound QRegion containing ONLY:
        //   1. The 32px baseline top bar (which encloses the 28px AuraStatusCapsule)
        //   2. Expanded AuraStatusPopover floating card below the bar (420x84)
        //   3. The exact bounding box of whichever flyout is currently visible/animating,
        //      queried dynamically from the QML item scene mapping to prevent drift.
        //
        // Both Wayland input_region (window->setMask) and org_kde_kwin_blur region stay
        // synchronized so blur & pointer routing follow animated flyouts cleanly.

        constexpr int kBarH = 32; // flat bar height (exclusive zone)
        struct ShellMaskState {
            int lastShellKbMode{0};
            int lastExclusiveZone{32};
            int lastShellLayer{0}; // 0 = Top, 1 = Overlay (AppGrid active)
            QRegion lastAppliedMask;
            QVector<tinexus::shell::ShellBridge::SurfaceBlurRect> lastAppliedBlurRects;
            QVector<tinexus::shell::ShellBridge::SurfaceBlurRect> pendingBlurRects;
            bool hasPendingBlur{false};
            bool hasAppliedInitialMask{false};
            bool lastHadOverlay{false};
            std::mutex pendingMutex;
        };
        auto maskState = std::make_shared<ShellMaskState>();
        maskState->lastExclusiveZone = kBarH;

        auto itemCornerRadius = [](QQuickItem* mat, float fallback = 28.0f) -> float {
            if (mat && mat->parentItem()) {
                const QVariant rv = mat->parentItem()->property("cornerRadius");
                if (rv.isValid()) return std::max(0.0f, rv.toFloat());
            }
            return fallback;
        };

        auto itemEffectiveOpacity = [](QQuickItem* item) -> float {
            double op = 1.0;
            for (QQuickItem* p = item; p; p = p->parentItem()) {
                op *= std::clamp(p->opacity(), 0.0, 1.0);
                if (op <= 0.001) return 0.0f;
            }
            return static_cast<float>(op);
        };

        auto mapItemRectToBounds = [](QQuickItem* item, const QRect& bounds) -> QRect {
            if (!item || item->width() <= 0.0 || item->height() <= 0.0) return QRect();
            const QRectF r = item->mapRectToScene(QRectF(0.0, 0.0, item->width(), item->height()));
            const int rx0 = static_cast<int>(std::lround(r.left()));
            const int ry0 = static_cast<int>(std::lround(r.top()));
            const int rx1 = static_cast<int>(std::lround(r.right()));
            const int ry1 = static_cast<int>(std::lround(r.bottom()));
            if (rx1 <= rx0 || ry1 <= ry0) return QRect();
            return QRect(rx0, ry0, rx1 - rx0, ry1 - ry0).intersected(bounds);
        };

        auto findVisibleJellyMaterial = [](QQuickItem* root) -> QQuickItem* {
            if (!root) return nullptr;
            QVector<QQuickItem*> stack;
            stack.push_back(root);
            while (!stack.isEmpty()) {
                QQuickItem* node = stack.takeLast();
                if (!node || !node->isVisible()) continue;
                if (node->objectName() == QLatin1String("jellyMaterialLayer") &&
                    node->width() > 0.0 && node->height() > 0.0) {
                    return node;
                }
                const auto children = node->childItems();
                for (qsizetype i = children.size() - 1; i >= 0; --i) {
                    stack.push_back(children[i]);
                }
            }
            return nullptr;
        };

        // Lambda: compute and apply the exact compound mask for current state
        auto applyInputMask = [window, &bridge, kBarH, maskState,
                               mapItemRectToBounds, findVisibleJellyMaterial,
                               itemCornerRadius, itemEffectiveOpacity](bool sendBlurOnly = false) {
            int w  = window->width();
            int cx = w / 2;
            const QRect bounds(0, 0, w, std::max(1, window->height()));
            QRegion mask;

            bool appGridVisible = bridge.appGridOpen();
            if (!appGridVisible) {
                if (auto* gridItem = window->findChild<QQuickItem*>(QStringLiteral("appGridOverview"))) {
                    QQuickItem* host = (gridItem->parentItem() && gridItem->parentItem()->parentItem())
                        ? gridItem->parentItem()->parentItem()
                        : nullptr;
                    const bool hostAnimating = host && (host->property("animatingVisible").toBool() || host->opacity() > 0.0);
                    if (gridItem->isVisible() && (host ? hostAnimating : (gridItem->opacity() > 0.0))) {
                        appGridVisible = true;
                    }
                }
            }

            const bool shutdownActive = (bridge.shutdownPhase() != QLatin1String("idle"));
            const bool shutdownExecuting = (bridge.shutdownPhase() == QLatin1String("executing"));
            const bool anyFlyoutActive =
                bridge.logoMenuOpen() || bridge.appMenuOpen() || bridge.appGridOpen() ||
                bridge.calendarOpen() || bridge.notificationsOpen() ||
                bridge.volumeFlyoutOpen() || bridge.brightnessFlyoutOpen() ||
                bridge.wifiFlyoutOpen() || bridge.auraHubOpen() ||
                bridge.clipboardHistoryOpen() ||
                bridge.powerConfirmationOpen() ||
                bridge.powerMenuOpen() || shutdownActive ||
                bridge.aptUpdateOpen() || bridge.notchExpanded();
            const QVariant qmlFsHide = window->property("fullscreenBarHidden");
            const bool fsHideTopBar = qmlFsHide.isValid()
                ? qmlFsHide.toBool()
                : (bridge.activeSpaceFullscreen() && !bridge.fullscreenBarPeeking() && !anyFlyoutActive);

            // 1. Mask TopBar: 32px normally, 1px top-edge peek strip in Dedicated Fullscreen Space, hidden in AppGridOverview
            if (!appGridVisible) {
                mask += QRect(0, 0, w, fsHideTopBar ? 1 : kBarH);
            }

            // 2. Dynamic geometry for open or closing-animation flyouts (including AuraStatusPopover)
            QVector<tinexus::shell::ShellBridge::SurfaceBlurRect> blurRects;
            if (!appGridVisible && !fsHideTopBar) {
                blurRects.push_back(tinexus::shell::ShellBridge::SurfaceBlurRect{0, 0, w, kBarH, 0.0f, 1.0f});
            }
            bool sawVisibleOverlay = appGridVisible;
            auto addFlyoutItemMask = [window, &bounds, &mask, &blurRects, &sawVisibleOverlay,
                                      &mapItemRectToBounds, &findVisibleJellyMaterial,
                                      &itemCornerRadius, &itemEffectiveOpacity](
                                         const char* objName, const QRect& fallbackRect, bool isOpen) {
                bool added = false;
                QQuickItem* item = nullptr;
                const auto matches = window->findChildren<QQuickItem*>(QString::fromLatin1(objName));
                for (QQuickItem* cand : matches) {
                    if (cand->property("shadowPad").isValid()) {
                        item = cand;
                        break;
                    }
                }
                if (!item && !matches.isEmpty()) {
                    item = matches.first();
                }

                if (item && item->isVisible() && item->width() > 0.0 && item->height() > 0.0) {
                    QQuickItem* maybeHost = (item->parentItem() && item->parentItem()->parentItem())
                        ? item->parentItem()->parentItem()
                        : nullptr;
                    const bool hasFlyoutHost = maybeHost && maybeHost->property("animatingVisible").isValid();
                    QQuickItem* host = hasFlyoutHost ? maybeHost : nullptr;
                    const float effOpacity = itemEffectiveOpacity(host ? host : item);
                    const bool hostVisible = (effOpacity > 0.005f);

                    const double padVal = item->property("shadowPad").isValid()
                        ? item->property("shadowPad").toDouble()
                        : 0.0;
                    const double pad = std::max(0.0, padVal);
                    const double innerW = std::max(1.0, item->width() - 2.0 * pad);
                    const double innerH = std::max(1.0, item->height() - 2.0 * pad);

                    if (hostVisible) {
                        sawVisibleOverlay = true;
                        // For floating-tile panels (AuraHub / Calendar), blur ONLY each visible tile's
                        // transformed jellyMaterialLayer intersected with any jellyClipContainer viewport,
                        // while keeping the outer card rect in input mask so inter-tile gaps close on click
                        // (absorbsCardInput: false) or absorb clicks (Calendar D-050).
                        if (item->property("perTileBlur").toBool()) {
                            const QRectF sceneRect = item->mapRectToScene(QRectF(pad, pad, innerW, innerH));
                            const int cx0 = static_cast<int>(std::lround(sceneRect.left()));
                            const int cy0 = static_cast<int>(std::lround(sceneRect.top()));
                            const int cx1 = static_cast<int>(std::lround(sceneRect.right()));
                            const int cy1 = static_cast<int>(std::lround(sceneRect.bottom()));
                            const QRect clipped = (cx1 > cx0 && cy1 > cy0)
                                ? QRect(cx0, cy0, cx1 - cx0, cy1 - cy0).intersected(bounds)
                                : QRect();
                            if (!clipped.isEmpty()) {
                                mask += clipped;
                                std::function<void(QQuickItem*, const QRect&)> collectBlurTiles =
                                    [&](QQuickItem* node, const QRect& activeClip) {
                                        if (!node || !node->isVisible()) return;
                                        QRect nextClip = activeClip;
                                        if (node->property("jellyClipContainer").toBool() &&
                                            node->width() > 0.0 && node->height() > 0.0) {
                                            const QRect cInt = mapItemRectToBounds(node, bounds);
                                            nextClip = activeClip.intersected(cInt);
                                            if (nextClip.isEmpty()) return;
                                        }
                                        if (node->property("jellyBlurTile").toBool() &&
                                            node->width() > 0.0 && node->height() > 0.0) {
                                            QQuickItem* tileMat = findVisibleJellyMaterial(node);
                                            QQuickItem* target = tileMat ? tileMat : node;
                                            const QRect tClipped = mapItemRectToBounds(target, nextClip);
                                            if (!tClipped.isEmpty()) {
                                                const float tOp = itemEffectiveOpacity(target);
                                                if (tOp > 0.005f) {
                                                    const float tCr = itemCornerRadius(tileMat, 26.0f);
                                                    blurRects.push_back(tinexus::shell::ShellBridge::SurfaceBlurRect{
                                                        tClipped.x(), tClipped.y(),
                                                        tClipped.width(), tClipped.height(),
                                                        tCr, tOp
                                                    });
                                                }
                                            }
                                            return;
                                        }
                                        for (QQuickItem* ch : node->childItems()) {
                                            collectBlurTiles(ch, nextClip);
                                        }
                                    };
                                collectBlurTiles(item, clipped);
                            }
                        } else {
                            // Non-tiled surfaces: track the actual transformed jellyMaterialLayer
                            // so host alignment, openOffsetY, slideX/swipeX, and jelly scale all match 1:1.
                            QQuickItem* mat = findVisibleJellyMaterial(item);
                            QRect clipped;
                            if (mat) {
                                clipped = mapItemRectToBounds(mat, bounds);
                            } else {
                                const QRectF sceneRect = item->mapRectToScene(QRectF(pad, pad, innerW, innerH));
                                const int rx0 = static_cast<int>(std::lround(sceneRect.left()));
                                const int ry0 = static_cast<int>(std::lround(sceneRect.top()));
                                const int rx1 = static_cast<int>(std::lround(sceneRect.right()));
                                const int ry1 = static_cast<int>(std::lround(sceneRect.bottom()));
                                if (rx1 > rx0 && ry1 > ry0) {
                                    clipped = QRect(rx0, ry0, rx1 - rx0, ry1 - ry0).intersected(bounds);
                                }
                            }
                            if (!clipped.isEmpty()) {
                                mask += clipped;
                                const float cr = itemCornerRadius(mat, 28.0f);
                                const float bOp = itemEffectiveOpacity(mat ? mat : item);
                                if (bOp > 0.005f) {
                                    blurRects.push_back(tinexus::shell::ShellBridge::SurfaceBlurRect{
                                        clipped.x(), clipped.y(),
                                        clipped.width(), clipped.height(),
                                        cr, bOp
                                    });
                                }
                            }
                        }
                        added = true;
                    } else if (!isOpen) {
                        // Host intentionally hidden / closing smoothly: do not add fallback rect
                        added = true;
                    } else {
                        // Open but opacity not yet > 0.005 (frame 0): MUST still include in input
                        // mask so clicks never fall through before the fade animation advances!
                        sawVisibleOverlay = true;
                        QRect openRect;
                        QQuickItem* mat = findVisibleJellyMaterial(item);
                        if (mat) {
                            openRect = mapItemRectToBounds(mat, bounds);
                        } else {
                            const QRectF sceneRect = item->mapRectToScene(QRectF(pad, pad, innerW, innerH));
                            const int rx0 = static_cast<int>(std::lround(sceneRect.left()));
                            const int ry0 = static_cast<int>(std::lround(sceneRect.top()));
                            const int rx1 = static_cast<int>(std::lround(sceneRect.right()));
                            const int ry1 = static_cast<int>(std::lround(sceneRect.bottom()));
                            if (rx1 > rx0 && ry1 > ry0) {
                                openRect = QRect(rx0, ry0, rx1 - rx0, ry1 - ry0).intersected(bounds);
                            }
                        }
                        if (!openRect.isEmpty()) {
                            mask += openRect;
                            added = true;
                        }
                    }
                }
                if (!added && isOpen) {
                    // Item not instantiated yet (frame 0 before Loader.onLoaded): keep input fallback
                    // but never emit a stale hardcoded blur rect on empty desktop.
                    sawVisibleOverlay = true;
                    mask += fallbackRect;
                }
            };

            if (appGridVisible) {
                mask = bounds;
                // AppGrid backdrop opacity is driven by SHELL_BLUR_STATE from AppGridOverview.qml.
                blurRects.push_back(tinexus::shell::ShellBridge::SurfaceBlurRect{
                    bounds.x(), bounds.y(), bounds.width(), bounds.height(), 0.0f, 1.0f
                });
            } else {
                addFlyoutItemMask("auraStatusPopover", QRect(cx - 224, 40, 448, 86), bridge.notchExpanded());
                addFlyoutItemMask("logoFlyout",   QRect(8, 40, 224, 274),        bridge.logoMenuOpen());
                addFlyoutItemMask("appsFlyout",   QRect(48, 40, 248, 360),       bridge.appMenuOpen());
                addFlyoutItemMask("calFlyout",    QRect(cx - 144, 40, 288, 216), bridge.calendarOpen());
                addFlyoutItemMask("notifFlyout",  QRect(w - 376, 40, 360, 182),  bridge.notificationsOpen());
                addFlyoutItemMask("volFlyout",    QRect(w - 310, 40, 272, 178),  bridge.volumeFlyoutOpen());
                addFlyoutItemMask("briFlyout",    QRect(w - 340, 40, 272, 118),  bridge.brightnessFlyoutOpen());
                addFlyoutItemMask("wifiFlyout",   QRect(w - 350, 40, 300, 310),  bridge.wifiFlyoutOpen());
                addFlyoutItemMask("auraHubFlyout", QRect(w - 304, 40, 288, 196), bridge.auraHubOpen());
                addFlyoutItemMask("clipboardFlyout", QRect(cx - 190, 56, 380, 400), bridge.clipboardHistoryOpen());
                addFlyoutItemMask("powerDialog",  QRect(cx - 220, 60, 440, 260),
                                  bridge.powerConfirmationOpen() || bridge.powerMenuOpen() ||
                                  (bridge.shutdownPhase() == QLatin1String("closing") || bridge.shutdownPhase() == QLatin1String("blocked")));
                addFlyoutItemMask("aptUpdateDialog", QRect(cx - 220, 52, 440, 288), bridge.aptUpdateOpen());
                addFlyoutItemMask("notifToast",   QRect(w - 368, 40, 350, 76),   bridge.toastVisible());
                addFlyoutItemMask("screenshotPreviewCard", QRect(w - 318, bounds.height() - 232, 300, 204), bridge.screenshotPreviewVisible());
            }
            if (shutdownExecuting) {
                mask = QRegion(bounds);
            }
            maskState->lastHadOverlay = sawVisibleOverlay || anyFlyoutActive || bridge.toastVisible() || bridge.screenshotPreviewVisible();

#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
            bool wantExclusiveKb = false;
            if (!sendBlurOnly) {
                const int desiredLayer = (appGridVisible || shutdownActive) ? 1 : 0;
                if (desiredLayer != maskState->lastShellLayer) {
                    maskState->lastShellLayer = desiredLayer;
                    if (auto* lsShell = LayerShellQt::Window::get(window)) {
                        lsShell->setLayer((appGridVisible || shutdownActive)
                            ? LayerShellQt::Window::LayerOverlay
                            : LayerShellQt::Window::LayerTop);
                    }
                }
                // Keep TopBar's exclusiveZone stable while Overview is open so maximized windows
                // never resize between work_area and full output height. LayerOverlay with
                // exclusive_zone > 0 still anchors to full_area (y=0), covering the top bar.
                const int desiredExcl = appGridVisible
                    ? ((maskState->lastExclusiveZone >= 0) ? maskState->lastExclusiveZone : kBarH)
                    : (bridge.activeSpaceFullscreen() ? 0 : kBarH);
                if (desiredExcl != maskState->lastExclusiveZone) {
                    maskState->lastExclusiveZone = desiredExcl;
                    if (auto* lsShell = LayerShellQt::Window::get(window)) {
                        lsShell->setExclusiveZone(desiredExcl);
                    }
                }
                wantExclusiveKb = bridge.clipboardHistoryOpen() || appGridVisible || shutdownExecuting;
                const bool wantKbInteractive =
                    wantExclusiveKb ||
                    bridge.logoMenuOpen() || bridge.appMenuOpen() || bridge.calendarOpen() ||
                    bridge.notificationsOpen() || bridge.volumeFlyoutOpen() ||
                    bridge.brightnessFlyoutOpen() || bridge.wifiFlyoutOpen() ||
                    bridge.auraHubOpen() ||
                    bridge.powerConfirmationOpen() ||
                    bridge.powerMenuOpen() || shutdownActive ||
                    bridge.aptUpdateOpen() || bridge.notchExpanded();
                const int kbMode = wantExclusiveKb ? 2 : (wantKbInteractive ? 1 : 0);
                if (kbMode != maskState->lastShellKbMode) {
                    maskState->lastShellKbMode = kbMode;
                    if (auto* lsShell = LayerShellQt::Window::get(window)) {
                        lsShell->setKeyboardInteractivity(
                            wantExclusiveKb
                                ? LayerShellQt::Window::KeyboardInteractivityExclusive
                                : (wantKbInteractive
                                    ? LayerShellQt::Window::KeyboardInteractivityOnDemand
                                    : LayerShellQt::Window::KeyboardInteractivityNone));
                    }
                }
            }
#endif

            const bool maskChanged = !sendBlurOnly && (!maskState->hasAppliedInitialMask || (mask != maskState->lastAppliedMask));
            bool blurChanged = false;
            {
                std::lock_guard<std::mutex> lk(maskState->pendingMutex);
                blurChanged = !maskState->hasAppliedInitialMask || (blurRects != maskState->lastAppliedBlurRects);
                if (blurChanged) {
                    maskState->lastAppliedBlurRects = blurRects;
                }
            }
            if (maskChanged) {
                maskState->lastAppliedMask = mask;
                window->setMask(mask);
                window->requestUpdate();
            }
            if (blurChanged) {
                if (!sendBlurOnly && (!window->isVisible() || blurRects.isEmpty())) {
                    {
                        std::lock_guard<std::mutex> lk(maskState->pendingMutex);
                        maskState->hasPendingBlur = false;
                        maskState->pendingBlurRects.clear();
                    }
                    bridge.syncShellBlurRectsDirect(!blurRects.isEmpty(), blurRects);
                } else {
                    std::lock_guard<std::mutex> lk(maskState->pendingMutex);
                    maskState->pendingBlurRects = blurRects;
                    maskState->hasPendingBlur = true;
                }
            }
            if (!sendBlurOnly) {
                maskState->hasAppliedInitialMask = true;
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
                if (wantExclusiveKb && !window->isActive()) {
                    window->requestActivate();
                }
#endif
            }
            if (maskChanged || blurChanged) {
                tinexus::log::debug("[shell] Applied dynamic compound input/blur mask (maskRects={} blurRects={} blurOnly={})",
                                    mask.rectCount(), blurRects.size(), sendBlurOnly);
            }
        };

        // Coalesce multiple QML layout/loader/flyout signals within the same frame into one
        // input-mask + blur-region commit to eliminate redundant Wayland surface commits.
        auto* maskSyncTimer = new QTimer(window);
        maskSyncTimer->setSingleShot(true);
        maskSyncTimer->setInterval(0);
        QObject::connect(maskSyncTimer, &QTimer::timeout, window, [applyInputMask]() { applyInputMask(false); });
        auto scheduleInputMask = [maskSyncTimer]() {
            if (!maskSyncTimer->isActive()) {
                maskSyncTimer->start();
            }
        };

        // Install single-owner event filter for auto-dismissing flyouts on focus loss
        auto* focusFilter = new tinexus::shell::ShellFocusFilter(window, &bridge);
        window->installEventFilter(focusFilter);

        // Apply initial idle mask
        applyInputMask();

        // Re-apply mask and sync focus-dismiss arm state whenever flyout or notch state changes
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::flyoutStateChanged,
                         window, [focusFilter, scheduleInputMask]() {
                             focusFilter->syncArmState();
                             scheduleInputMask();
                         });
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::shutdownStateChanged,
                         window, [focusFilter, scheduleInputMask]() {
                             focusFilter->syncArmState();
                             scheduleInputMask();
                         });
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::notchExpandedChanged,
                         window, [focusFilter, scheduleInputMask]() {
                             focusFilter->syncArmState();
                             scheduleInputMask();
                         });

        // Re-apply whenever toast visibility changes
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::toastVisibleChanged,
                         window, scheduleInputMask);

        // Re-apply whenever screenshot preview card appears or dismisses
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::screenshotPreviewChanged,
                         window, scheduleInputMask);

        // Re-apply whenever AuraStatusCapsule popover expands or collapses
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::notchExpandedChanged,
                         window, scheduleInputMask);

        // Re-apply when active Space enters/leaves Dedicated Fullscreen Space or peeks
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::workspaceStateChanged,
                         window, scheduleInputMask);
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::fullscreenBarPeekingChanged,
                         window, scheduleInputMask);

        // Re-apply when QML flyout loaders / spring animations settle
        QObject::connect(&bridge, &tinexus::shell::ShellBridge::overlayGeometrySyncRequested,
                         window, scheduleInputMask);

        // Track animated glass cards right at afterSynchronizing (GUI thread is paused while
        // the exact scene-graph frame about to be drawn and swapped is locked in), then
        // tinexus-comp promotes slot.pending atomically on the matching WLR_SURFACE_STATE_BUFFER commit.
        // Idle desktop returns immediately in O(1); commits only occur when mask/blur rects change.
        QObject::connect(window, &QQuickWindow::frameSwapped, window,
                         [&bridge, maskState]() {
                             QVector<tinexus::shell::ShellBridge::SurfaceBlurRect> toSend;
                             {
                                 std::lock_guard<std::mutex> lk(maskState->pendingMutex);
                                 if (!maskState->hasPendingBlur) return;
                                 toSend = std::move(maskState->pendingBlurRects);
                                 maskState->hasPendingBlur = false;
                             }
                             bridge.syncShellBlurRectsDirect(!toSend.isEmpty(), toSend);
                         }, Qt::QueuedConnection);

        QObject::connect(window, &QQuickWindow::afterSynchronizing, window,
                         [&bridge, maskState, applyInputMask]() {
                             const bool anyActive =
                                 maskState->lastHadOverlay || bridge.toastVisible() || bridge.appGridOpen() ||
                                 bridge.logoMenuOpen() || bridge.appMenuOpen() ||
                                 bridge.calendarOpen() || bridge.notificationsOpen() ||
                                 bridge.volumeFlyoutOpen() || bridge.brightnessFlyoutOpen() ||
                                 bridge.wifiFlyoutOpen() || bridge.auraHubOpen() ||
                                 bridge.clipboardHistoryOpen() ||
                                 bridge.powerConfirmationOpen() || bridge.powerMenuOpen() ||
                                 (bridge.shutdownPhase() != QLatin1String("idle")) ||
                                 bridge.aptUpdateOpen() || bridge.notchExpanded();
                             if (!anyActive) return;
                             applyInputMask(true);
                         }, Qt::DirectConnection);

        // Re-apply if window width/height changes (e.g. dynamic output resize or AppGridOverview expansion)
        QObject::connect(window, &QWindow::widthChanged, window,
                         [scheduleInputMask](int /*newW*/) { scheduleInputMask(); });
        QObject::connect(window, &QWindow::heightChanged, window,
                         [scheduleInputMask](int /*newH*/) { scheduleInputMask(); });

        window->show();
        applyInputMask();
    }

    // Load secondary Alt+Tab HUD overlay window (LayerOverlay, zero keyboard-grab steal)
    const QString altTabQmlPath = QFileInfo(qmlPath).absolutePath() + QStringLiteral("/AltTabHudWindow.qml");
    if (QFileInfo::exists(altTabQmlPath)) {
        QQmlComponent altComp(&engine, QUrl::fromLocalFile(altTabQmlPath));
        QObject* altObj = altComp.create(engine.rootContext());
        if (auto* altWin = qobject_cast<QQuickWindow*>(altObj)) {
            altObj->setParent(&engine);
            bridge.setAltTabWindow(altWin);
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
            if (auto* lsAlt = LayerShellQt::Window::get(altWin)) {
                lsAlt->setLayer(LayerShellQt::Window::LayerOverlay);
                lsAlt->setAnchors(LayerShellQt::Window::Anchors::fromInt(
                    LayerShellQt::Window::AnchorTop |
                    LayerShellQt::Window::AnchorBottom |
                    LayerShellQt::Window::AnchorLeft |
                    LayerShellQt::Window::AnchorRight));
                lsAlt->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                lsAlt->setExclusiveZone(-1);
                lsAlt->setScope(QStringLiteral("tinexus-alttab"));
                // Decision 1: Alt+Tab opens on the screen with the pointer.
                lsAlt->setWantsToBeOnActiveScreen(true);
            }
#endif
            struct AltTabMaskState {
                QRegion lastAltTabMask;
                QRect lastAltTabBlurRect;
                float lastAltTabBlurOpacity{0.0f};
                bool lastAltTabBlurVisible{false};
                bool hasAppliedAltTab{false};
            };
            auto altState = std::make_shared<AltTabMaskState>();
            auto applyAltTabMask = [altWin, &bridge, altState]() {
                QRegion mask;
                QRect blurRect;
                bool blurVis = false;
                float blurOp = 0.0f;
                const QRect bounds(0, 0, std::max(1, altWin->width()), std::max(1, altWin->height()));
                if (auto* card = altWin->findChild<QQuickItem*>(QStringLiteral("altTabHudCard"))) {
                    QQuickItem* mat = nullptr;
                    QVector<QQuickItem*> stack;
                    stack.push_back(card);
                    while (!stack.isEmpty()) {
                        QQuickItem* node = stack.takeLast();
                        if (!node || !node->isVisible()) continue;
                        if (node->objectName() == QLatin1String("jellyMaterialLayer") &&
                            node->width() > 0.0 && node->height() > 0.0) {
                            mat = node;
                            break;
                        }
                        const auto children = node->childItems();
                        for (qsizetype i = children.size() - 1; i >= 0; --i) {
                            stack.push_back(children[i]);
                        }
                    }
                    QQuickItem* target = mat ? mat : card;
                    const QRectF r = target->mapRectToScene(QRectF(0.0, 0.0, target->width(), target->height()));
                    const int rx0 = static_cast<int>(std::lround(r.left()));
                    const int ry0 = static_cast<int>(std::lround(r.top()));
                    const int rx1 = static_cast<int>(std::lround(r.right()));
                    const int ry1 = static_cast<int>(std::lround(r.bottom()));
                    if (rx1 > rx0 && ry1 > ry0) {
                        const QRect clipped = QRect(rx0, ry0, rx1 - rx0, ry1 - ry0).intersected(bounds);
                        if (!clipped.isEmpty()) {
                            if (bridge.alttabVisible()) {
                                mask = QRegion(clipped);
                            }
                            const float op = static_cast<float>(std::clamp(card->opacity(), 0.0, 1.0));
                            if (altWin->isVisible() && op > 0.005f) {
                                blurVis = true;
                                blurRect = clipped;
                                blurOp = op;
                            }
                        }
                    }
                } else if (bridge.alttabVisible()) {
                    const int count = std::min(32, static_cast<int>(bridge.alttabEntries().size()));
                    const int cols = (count <= 5) ? std::max(1, count) : (count <= 9 ? 3 : 5);
                    const int rows = std::max(1, (count + cols - 1) / cols);
                    const int cw = std::min(altWin->width() - 48, std::max(380, cols * 196 + (cols - 1) * 12 + 40));
                    const int ch = std::min(altWin->height() - 64, std::max(220, rows * 144 + (rows - 1) * 12 + 76));
                    mask = QRegion(QRect(
                        std::max(0, (altWin->width() - cw) / 2),
                        std::max(0, (altWin->height() - ch) / 2),
                        cw, ch));
                }
                if (!altState->hasAppliedAltTab || mask != altState->lastAltTabMask) {
                    altState->lastAltTabMask = mask;
                    altWin->setMask(mask);
                }
                if (!altState->hasAppliedAltTab || blurVis != altState->lastAltTabBlurVisible ||
                    blurRect != altState->lastAltTabBlurRect ||
                    std::fabs(blurOp - altState->lastAltTabBlurOpacity) > 0.01f) {
                    altState->lastAltTabBlurVisible = blurVis;
                    altState->lastAltTabBlurRect = blurRect;
                    altState->lastAltTabBlurOpacity = blurOp;
                    bridge.syncAltTabBlur(blurVis, blurRect.x(), blurRect.y(), blurRect.width(), blurRect.height(), blurOp);
                }
                altState->hasAppliedAltTab = true;
            };
            applyAltTabMask();
            QObject::connect(altWin, &QQuickWindow::afterAnimating, altWin,
                             [altWin, altState, applyAltTabMask]() {
                                 if (!altWin->isVisible() && !altState->lastAltTabBlurVisible) return;
                                 applyAltTabMask();
                             });
            QObject::connect(&bridge, &tinexus::shell::ShellBridge::alttabChanged, altWin, [altWin, applyAltTabMask]() {
                QTimer::singleShot(0, altWin, applyAltTabMask);
            });
            QObject::connect(&bridge, &tinexus::shell::ShellBridge::appearanceChanged, altWin, [altWin, applyAltTabMask]() {
                QTimer::singleShot(0, altWin, applyAltTabMask);
            });
            QObject::connect(altWin, &QWindow::widthChanged, altWin, [applyAltTabMask](int) {
                applyAltTabMask();
            });
            QObject::connect(altWin, &QWindow::heightChanged, altWin, [applyAltTabMask](int) {
                applyAltTabMask();
            });
        } else if (altComp.isError()) {
            for (const auto& err : altComp.errors()) {
                std::cerr << "[tinexus-shell] AltTabHudWindow QML error: " << err.toString().toStdString() << std::endl;
            }
            delete altObj;
        }
    }

    // Decision 1: Top bar on every screen; Overview covers every screen; Identify badges on every screen.
    const QString secTopBarPath = QFileInfo(qmlPath).absolutePath() + QStringLiteral("/SecondaryTopBar.qml");
    const QString secOverviewPath = QFileInfo(qmlPath).absolutePath() + QStringLiteral("/SecondaryOverviewWindow.qml");
    const QString identifyPath = QFileInfo(qmlPath).absolutePath() + QStringLiteral("/DisplayIdentifyOverlay.qml");

    struct ScreenExtras {
        QPointer<QQuickWindow> topBar;
        QPointer<QQuickWindow> overview;
        QPointer<QQuickWindow> identify;
    };
    auto screenExtras = std::make_shared<QHash<QScreen*, ScreenExtras>>();

    auto pickPrimaryScreen = [&]() -> QScreen* {
        const QString pref = tinexus::shell::ShellBridge::readPrimaryOutputConnector();
        if (!pref.isEmpty()) {
            for (QScreen* s : QGuiApplication::screens()) {
                if (s && s->name() == pref) return s;
            }
        }
        return QGuiApplication::primaryScreen();
    };

    auto syncMultiScreenWindows = [&, screenExtras, secTopBarPath, secOverviewPath, identifyPath, pickPrimaryScreen]() {
        QScreen* prim = pickPrimaryScreen();
        if (window && prim && window->screen() != prim) {
            window->setScreen(prim);
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
            if (auto* ls = LayerShellQt::Window::get(window)) {
                ls->setScreen(prim);
                ls->setWantsToBeOnActiveScreen(false);
            }
#endif
        }

        const auto mirrored = tinexus::common::read_mirrored_outputs();
        const QList<QScreen*> screens = QGuiApplication::screens();
        // Remove destroyed/disconnected screens
        for (auto it = screenExtras->begin(); it != screenExtras->end();) {
            if (!screens.contains(it.key())) {
                if (it->topBar) it->topBar->deleteLater();
                if (it->overview) it->overview->deleteLater();
                if (it->identify) it->identify->deleteLater();
                it = screenExtras->erase(it);
            } else {
                ++it;
            }
        }

        for (int i = 0; i < screens.size(); ++i) {
            QScreen* scr = screens[i];
            if (!scr) continue;
            ScreenExtras& ex = (*screenExtras)[scr];
            const bool isPrimary = (scr == prim);
            const bool isMirrored = !isPrimary && mirrored.contains(scr->name().toStdString());

            // Identify badge on every screen (click-through)
            if (!ex.identify && QFileInfo::exists(identifyPath)) {
                QQmlComponent comp(&engine, QUrl::fromLocalFile(identifyPath));
                QObject* obj = comp.create(engine.rootContext());
                if (auto* iw = qobject_cast<QQuickWindow*>(obj)) {
                    obj->setParent(&engine);
                    iw->setScreen(scr);
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
                    if (auto* ls = LayerShellQt::Window::get(iw)) {
                        ls->setScreen(scr);
                        ls->setLayer(LayerShellQt::Window::LayerOverlay);
                        ls->setExclusiveZone(-1);
                        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                        ls->setScope(QStringLiteral("tinexus-identify"));
                    }
#endif
                    iw->setMask(QRegion()); // strictly click-through
                    ex.identify = iw;
                }
            }
            if (ex.identify) {
                int badgeNum = i + 1;
                bool badgePrim = isPrimary;
                for (const QVariant& v : bridge.identifyEntries()) {
                    const QVariantMap m = v.toMap();
                    if (m.value(QStringLiteral("connector")).toString() == scr->name()) {
                        badgeNum = m.value(QStringLiteral("index")).toInt();
                        badgePrim = m.value(QStringLiteral("primary")).toBool();
                        break;
                    }
                }
                ex.identify->setProperty("badgeNumber", badgeNum);
                ex.identify->setProperty("connectorName", scr->name());
                ex.identify->setProperty("isPrimary", badgePrim);
            }

            if (isPrimary || isMirrored) {
                if (ex.topBar) { ex.topBar->deleteLater(); ex.topBar = nullptr; }
                if (ex.overview) { ex.overview->deleteLater(); ex.overview = nullptr; }
                continue;
            }

            // Secondary TopBar
            if (!ex.topBar && QFileInfo::exists(secTopBarPath)) {
                QQmlComponent comp(&engine, QUrl::fromLocalFile(secTopBarPath));
                QObject* obj = comp.create(engine.rootContext());
                if (auto* tw = qobject_cast<QQuickWindow*>(obj)) {
                    obj->setParent(&engine);
                    tw->setScreen(scr);
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
                    if (auto* ls = LayerShellQt::Window::get(tw)) {
                        ls->setScreen(scr);
                        ls->setWantsToBeOnActiveScreen(false);
                        ls->setLayer(LayerShellQt::Window::LayerTop);
                        ls->setAnchors(LayerShellQt::Window::Anchors::fromInt(
                            LayerShellQt::Window::AnchorTop |
                            LayerShellQt::Window::AnchorLeft |
                            LayerShellQt::Window::AnchorRight));
                        ls->setExclusiveZone(32);
                        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                        ls->setScope(QStringLiteral("tinexus-shell-secondary"));
                    }
#endif
                    tw->show();
                    ex.topBar = tw;
                }
            }

            // Secondary Overview cover
            if (!ex.overview && QFileInfo::exists(secOverviewPath)) {
                QQmlComponent comp(&engine, QUrl::fromLocalFile(secOverviewPath));
                QObject* obj = comp.create(engine.rootContext());
                if (auto* ow = qobject_cast<QQuickWindow*>(obj)) {
                    obj->setParent(&engine);
                    ow->setScreen(scr);
                    ow->setProperty("outputLabel", scr->name());
#if defined(HAVE_LAYERSHELL) && HAVE_LAYERSHELL
                    if (auto* ls = LayerShellQt::Window::get(ow)) {
                        ls->setScreen(scr);
                        ls->setWantsToBeOnActiveScreen(false);
                        ls->setLayer(LayerShellQt::Window::LayerOverlay);
                        ls->setAnchors(LayerShellQt::Window::Anchors::fromInt(
                            LayerShellQt::Window::AnchorTop |
                            LayerShellQt::Window::AnchorBottom |
                            LayerShellQt::Window::AnchorLeft |
                            LayerShellQt::Window::AnchorRight));
                        ls->setExclusiveZone(-1);
                        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
                        ls->setScope(QStringLiteral("tinexus-overview-secondary"));
                    }
#endif
                    ex.overview = ow;
                }
            }
        }
    };

    syncMultiScreenWindows();
    QObject::connect(&app, &QGuiApplication::screenAdded, &engine, [syncMultiScreenWindows](QScreen*) {
        syncMultiScreenWindows();
    });
    QObject::connect(&app, &QGuiApplication::screenRemoved, &engine, [syncMultiScreenWindows](QScreen*) {
        syncMultiScreenWindows();
    });
    QObject::connect(&app, &QGuiApplication::primaryScreenChanged, &engine, [syncMultiScreenWindows](QScreen*) {
        syncMultiScreenWindows();
    });
    QObject::connect(&bridge, &tinexus::shell::ShellBridge::identifyStateChanged, &engine, syncMultiScreenWindows);

    // Watch compositor outputs telemetry so changing Primary Display moves TopBar dynamically.
    const QString outputsPath = QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir() + "/outputs");
    QFileSystemWatcher outputsWatcher;
    if (QFileInfo::exists(outputsPath)) {
        outputsWatcher.addPath(outputsPath);
    }
    QObject::connect(&outputsWatcher, &QFileSystemWatcher::fileChanged, &engine, [&outputsWatcher, outputsPath, syncMultiScreenWindows]() {
        if (QFileInfo::exists(outputsPath) && !outputsWatcher.files().contains(outputsPath)) {
            outputsWatcher.addPath(outputsPath);
        }
        syncMultiScreenWindows();
    });

    return app.exec();
}
