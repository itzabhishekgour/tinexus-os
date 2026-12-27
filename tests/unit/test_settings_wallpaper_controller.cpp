// SPDX-License-Identifier: GPL-2.0-or-later
#include "controllers/PersonalizationController.hpp"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QUrl>
#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <iostream>

#define CHECK_TRUE(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "FAILED: " #cond " at line " << __LINE__ << "\n"; \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(int argc, char* argv[]) {
    QTemporaryDir sandbox;
    CHECK_TRUE(sandbox.isValid());
    const QString home = sandbox.path() + QStringLiteral("/home");
    const QString xdgData = sandbox.path() + QStringLiteral("/data");
    const QString xdgCfg = sandbox.path() + QStringLiteral("/cfg");
    const QString xdgCache = sandbox.path() + QStringLiteral("/cache");
    const QString xdgRt = sandbox.path() + QStringLiteral("/rt");
    const QString wallsDir = home + QStringLiteral("/Pictures/Wallpapers");
    const QString srcA = sandbox.path() + QStringLiteral("/src_a");
    const QString srcB = sandbox.path() + QStringLiteral("/src_b");
    for (const QString& d : {wallsDir, xdgData, xdgCfg, xdgCache, xdgRt, srcA, srcB}) {
        QDir().mkpath(d);
    }

    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("HOME", home.toUtf8());
    qputenv("XDG_DATA_HOME", xdgData.toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgCfg.toUtf8());
    qputenv("XDG_CACHE_HOME", xdgCache.toUtf8());
    qputenv("XDG_RUNTIME_DIR", xdgRt.toUtf8());

    QGuiApplication app(argc, argv);

    // Prepare test assets: BMP, WebP, corrupt PNG, and two distinct images with identical name
    QImage bmpImg(64, 48, QImage::Format_RGB32);
    bmpImg.fill(QColor(20, 80, 180));
    const QString bmpPath = wallsDir + QStringLiteral("/sky.bmp");
    CHECK_TRUE(bmpImg.save(bmpPath, "BMP"));

    QImage webpImg(64, 48, QImage::Format_RGB32);
    webpImg.fill(QColor(220, 110, 20));
    const QString webpPath = wallsDir + QStringLiteral("/sunset.webp");
    CHECK_TRUE(webpImg.save(webpPath, "WEBP"));

    const QString corruptPath = wallsDir + QStringLiteral("/broken.png");
    {
        QFile f(corruptPath);
        CHECK_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("\x89PNG\r\n\x1a\nCORRUPT");
    }

    QImage redImg(32, 32, QImage::Format_RGB32);
    redImg.fill(QColor(240, 20, 20));
    const QString sameNameA = srcA + QStringLiteral("/photo.png");
    CHECK_TRUE(redImg.save(sameNameA, "PNG"));

    QImage greenImg(32, 32, QImage::Format_RGB32);
    greenImg.fill(QColor(20, 220, 60));
    const QString sameNameB = srcB + QStringLiteral("/photo.png");
    CHECK_TRUE(greenImg.save(sameNameB, "PNG"));

    tinexus::settings_ui::PersonalizationController ctrl;
    int bmpIdx = -1;
    int webpIdx = -1;
    int corruptIdx = -1;
    const QVariantList list = ctrl.wallpapers();
    for (int i = 0; i < list.size(); ++i) {
        const QString p = list[i].toMap().value(QStringLiteral("path")).toString();
        if (p.endsWith(QStringLiteral("/sky.bmp"))) bmpIdx = i;
        if (p.endsWith(QStringLiteral("/sunset.webp"))) webpIdx = i;
        if (p.endsWith(QStringLiteral("/broken.png"))) corruptIdx = i;
    }

    // 1. .bmp is scanned and selectable
    CHECK_TRUE(bmpIdx >= 0);
    ctrl.setSelectedWallpaperIndex(bmpIdx);
    CHECK_TRUE(ctrl.selectedWallpaperIndex() == bmpIdx);
    CHECK_TRUE(ctrl.wallpaperDarkPath().endsWith(QStringLiteral("/sky.bmp")));

    // 2. .webp selected directly from scanned folder is converted to cached PNG
    CHECK_TRUE(webpIdx >= 0);
    ctrl.setSelectedWallpaperIndex(webpIdx);
    CHECK_TRUE(ctrl.selectedWallpaperIndex() == webpIdx);
    CHECK_TRUE(ctrl.wallpaperDarkPath().endsWith(QStringLiteral(".png")));
    CHECK_TRUE(QFileInfo::exists(ctrl.wallpaperDarkPath()));

    // 3. Corrupt image is rejected (does not change selection)
    const int prevIdx = ctrl.selectedWallpaperIndex();
    if (corruptIdx >= 0) {
        ctrl.setSelectedWallpaperIndex(corruptIdx);
        CHECK_TRUE(ctrl.selectedWallpaperIndex() == prevIdx);
    }

    // 4. Same-named import with different bytes does NOT silently overwrite
    ctrl.importAndSelectWallpaper(QUrl::fromLocalFile(sameNameA));
    const QString firstImported = ctrl.wallpaperDarkPath();
    CHECK_TRUE(firstImported.endsWith(QStringLiteral("/photo.png")));
    ctrl.importAndSelectWallpaper(QUrl::fromLocalFile(sameNameB));
    const QString secondImported = ctrl.wallpaperDarkPath();
    CHECK_TRUE(secondImported != firstImported);
    CHECK_TRUE(secondImported.contains(QStringLiteral("photo (2).png")));
    CHECK_TRUE(QFileInfo::exists(firstImported));
    CHECK_TRUE(QFileInfo::exists(secondImported));
    // Verify original file pixels are still red
    CHECK_TRUE(QImage(firstImported).pixelColor(10, 10).red() > 200);
    CHECK_TRUE(QImage(secondImported).pixelColor(10, 10).green() > 200);

    // 5. wallpaperMode normalizes and emits settingModified
    QString lastKey;
    QVariant lastVal;
    QObject::connect(&ctrl, &tinexus::settings_ui::PersonalizationController::settingModified,
                     &app, [&](const QString& k, const QVariant& v) { lastKey = k; lastVal = v; });
    ctrl.setWallpaperMode(QStringLiteral("fit"));
    CHECK_TRUE(ctrl.wallpaperMode() == QStringLiteral("fit"));
    CHECK_TRUE(lastKey == QStringLiteral("wallpaper_mode"));
    CHECK_TRUE(lastVal.toString() == QStringLiteral("fit"));
    ctrl.setWallpaperMode(QStringLiteral("centre"));
    CHECK_TRUE(ctrl.wallpaperMode() == QStringLiteral("center"));

    std::cout << "SETTINGS_WALLPAPER_CONTROLLER_TESTS_PASSED=1\n";
    return 0;
}
