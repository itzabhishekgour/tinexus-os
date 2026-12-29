// SPDX-License-Identifier: GPL-2.0-or-later
#include "PersonalizationController.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/logger.hpp>
#include <common/RuntimePaths.hpp>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <algorithm>
#include <unordered_set>

namespace tinexus::settings_ui {

namespace {
constexpr int ACCENT_COUNT = static_cast<int>(tinexus::common::kTinexusAccentSwatches.size());
constexpr double kFontScales[] = {0.90, 1.00, 1.12, 1.25};

QString formatFileSize(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(bytes / 1024);
    return QStringLiteral("%1 MB").arg(QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 1));
}

QString prettifyWallpaperName(const QString& baseName) {
    QString clean = baseName;
    clean.replace(QLatin1Char('-'), QLatin1Char(' '));
    clean.replace(QLatin1Char('_'), QLatin1Char(' '));
    QStringList words = clean.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (QString& w : words) {
        if (!w.isEmpty()) w[0] = w[0].toUpper();
    }
    return words.join(QLatin1Char(' '));
}

void pushWallpaperOverDbus(const QString& path, uint8_t mode, bool isDynamic) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    auto sendCall = [&](const QString& svc, const QString& objPath, const QString& iface) {
        QDBusMessage msg = QDBusMessage::createMethodCall(svc, objPath, iface, QStringLiteral("SetWallpaper"));
        msg << path << static_cast<uchar>(mode) << isDynamic << static_cast<ushort>(250);
        bus.send(msg);
    };
    sendCall(tinexus::common::dbus::qservice::Wallpaper(),
             tinexus::common::dbus::qpath::Wallpaper(),
             tinexus::common::dbus::qinterface::Wallpaper());
    sendCall(tinexus::common::dbus::qservice::legacy::Wallpaper(),
             tinexus::common::dbus::qpath::legacy::Wallpaper(),
             tinexus::common::dbus::qinterface::legacy::Wallpaper());
}

QString resolveWallpaperDataDir() {
    const QString dataHome = QString::fromLocal8Bit(
        std::getenv("XDG_DATA_HOME") ? std::getenv("XDG_DATA_HOME") : "");
    const QString homeDir = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
    if (dataHome.isEmpty() && homeDir.isEmpty()) return {};
    return (!dataHome.isEmpty() ? dataHome : (homeDir + QStringLiteral("/.local/share")))
         + QStringLiteral("/tinexus/wallpapers");
}

bool filesHaveSameBytes(const QString& a, const QString& b) {
    QFile fa(a), fb(b);
    if (fa.size() != fb.size()) return false;
    if (!fa.open(QIODevice::ReadOnly) || !fb.open(QIODevice::ReadOnly)) return false;
    constexpr qint64 kChunk = 65536;
    while (!fa.atEnd()) {
        if (fa.read(kChunk) != fb.read(kChunk)) return false;
    }
    return true;
}

QString uniqueImportDestPath(const QString& dir, const QString& baseName, const QString& suffix,
                             const QString& srcPathForDupCheck) {
    const QString ext = suffix.isEmpty() ? QString() : (QLatin1Char('.') + suffix);
    QString cand = dir + QLatin1Char('/') + baseName + ext;
    if (!QFileInfo::exists(cand)) return cand;
    if (!srcPathForDupCheck.isEmpty() &&
        (QFileInfo(srcPathForDupCheck).canonicalFilePath() == QFileInfo(cand).canonicalFilePath() ||
         filesHaveSameBytes(srcPathForDupCheck, cand))) {
        return cand;
    }
    for (int n = 2; n < 1000; ++n) {
        cand = dir + QLatin1Char('/') + baseName + QStringLiteral(" (%1)").arg(n) + ext;
        if (!QFileInfo::exists(cand)) return cand;
        if (!srcPathForDupCheck.isEmpty() && filesHaveSameBytes(srcPathForDupCheck, cand)) {
            return cand;
        }
    }
    return dir + QLatin1Char('/') + baseName + QStringLiteral("_import") + ext;
}

QString convertWebpToCachedPng(const QString& srcPath, QString& errOut) {
    QImageReader reader(srcPath);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        errOut = QStringLiteral("Could not decode WebP image");
        return {};
    }
    const QSize sz = reader.size();
    if (sz.isValid() && (sz.width() > 16384 || sz.height() > 16384)) {
        errOut = QStringLiteral("Image dimensions are too large");
        return {};
    }
    QImage img = reader.read();
    if (img.isNull()) {
        errOut = QStringLiteral("Could not decode WebP image");
        return {};
    }
    const QString cacheEnv = QString::fromLocal8Bit(
        std::getenv("XDG_CACHE_HOME") ? std::getenv("XDG_CACHE_HOME") : "");
    const QString homeDir = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
    const QString cacheDir = (!cacheEnv.isEmpty() ? cacheEnv : (homeDir + QStringLiteral("/.cache")))
                           + QStringLiteral("/tinexus/wallpaper-webp");
    QDir().mkpath(cacheDir);
    const QFileInfo fi(srcPath);
    const QString key = QString::fromLatin1(
        QString(fi.canonicalFilePath() + QLatin1Char('|') +
                QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|') +
                QString::number(fi.size())).toUtf8().toHex().right(24));
    const QString outPath = cacheDir + QLatin1Char('/') + fi.completeBaseName() + QLatin1Char('_') + key + QStringLiteral(".png");
    if (!QFileInfo::exists(outPath)) {
        const QString tmpPath = outPath + QStringLiteral(".tmp");
        if (!img.save(tmpPath, "PNG")) {
            QFile::remove(tmpPath);
            errOut = QStringLiteral("Failed to save converted wallpaper image");
            return {};
        }
        QFile::remove(outPath);
        if (!QFile::rename(tmpPath, outPath)) {
            QFile::remove(tmpPath);
            errOut = QStringLiteral("Failed to finalize converted wallpaper image");
            return {};
        }
    }
    return outPath;
}
} // anonymous namespace

PersonalizationController::PersonalizationController(QObject* parent)
    : QObject(parent)
{
    scanWallpapers();
    auto* autoTimer = new QTimer(this);
    autoTimer->setInterval(30000);
    connect(autoTimer, &QTimer::timeout, this, [this]() {
        if (m_themeMode.compare(QStringLiteral("Auto"), Qt::CaseInsensitive) == 0) {
            emit themeModeChanged();
            emit accentColorChanged();
        }
    });
    autoTimer->start();
}

bool PersonalizationController::darkMode() const {
    return tinexus::common::resolve_dark_mode_for_theme(m_themeMode.toStdString());
}

double PersonalizationController::fontScale() const {
    return kFontScales[std::clamp(m_fontSizeIndex, 0, 3)];
}

void PersonalizationController::setFontSizeIndexSilent(int index) {
    index = std::clamp(index, 0, 3);
    if (m_fontSizeIndex != index) {
        m_fontSizeIndex = index;
        emit fontSizeIndexChanged();
    }
}

void PersonalizationController::setFontSizeIndex(int index) {
    index = std::clamp(index, 0, 3);
    if (m_fontSizeIndex != index) {
        m_fontSizeIndex = index;
        emit fontSizeIndexChanged();
        static constexpr const char* kFontLabels[] = {"Small", "Default", "Large", "Larger"};
        emit toastRequested(QStringLiteral("Text size set to %1").arg(QString::fromLatin1(kFontLabels[index])), false);
        emit settingModified(QStringLiteral("font_size_idx"), index);
    }
}

void PersonalizationController::setAlttabStyleSilent(const QString& style) {
    const QString norm = (style.trimmed().compare(QStringLiteral("stage"), Qt::CaseInsensitive) == 0)
        ? QStringLiteral("stage") : QStringLiteral("grid");
    if (m_alttabStyle != norm) {
        m_alttabStyle = norm;
        emit alttabStyleChanged();
    }
}

void PersonalizationController::setAlttabStyle(const QString& style) {
    const QString norm = (style.trimmed().compare(QStringLiteral("stage"), Qt::CaseInsensitive) == 0)
        ? QStringLiteral("stage") : QStringLiteral("grid");
    if (m_alttabStyle != norm) {
        m_alttabStyle = norm;
        emit alttabStyleChanged();
        const QString label = (norm == QStringLiteral("stage"))
            ? QStringLiteral("Jelly stage") : QStringLiteral("Live grid");
        emit toastRequested(QStringLiteral("Window switcher set to %1").arg(label), false);
        emit settingModified(QStringLiteral("alttab_style"), norm);
    }
}

void PersonalizationController::setReducedMotionSilent(bool enabled) {
    if (m_reducedMotion != enabled) {
        m_reducedMotion = enabled;
        emit reducedMotionChanged();
    }
}

void PersonalizationController::setReducedMotion(bool enabled) {
    if (m_reducedMotion != enabled) {
        m_reducedMotion = enabled;
        emit reducedMotionChanged();
        emit toastRequested(
            enabled ? QStringLiteral("Reduce Motion enabled")
                    : QStringLiteral("Reduce Motion disabled"),
            false);
        emit settingModified(QStringLiteral("reduced_motion"), enabled);
    }
}

void PersonalizationController::setWallpaperModeSilent(const QString& mode) {
    const QString norm = QString::fromStdString(
        tinexus::common::normalize_wallpaper_mode(mode.toStdString()));
    if (m_wallpaperMode != norm) {
        m_wallpaperMode = norm;
        emit wallpaperModeChanged();
    }
}

void PersonalizationController::setWallpaperMode(const QString& mode) {
    const QString norm = QString::fromStdString(
        tinexus::common::normalize_wallpaper_mode(mode.toStdString()));
    if (m_wallpaperMode == norm) return;
    m_wallpaperMode = norm;
    emit wallpaperModeChanged();
    emit settingModified(QStringLiteral("wallpaper_mode"), norm);

    // Re-apply active wallpaper immediately with the new fit mode (converting .webp if needed)
    if (m_selectedWallpaperIndex >= 0 && m_selectedWallpaperIndex < m_wallpapers.size()) {
        const QVariantMap entry = m_wallpapers[m_selectedWallpaperIndex].toMap();
        const bool isDyn = entry.value(QStringLiteral("isDynamic")).toBool();
        const QString lightPath = entry.value(QStringLiteral("lightPath")).toString();
        const QString darkPath = entry.value(QStringLiteral("darkPath")).toString();
        const QString fallbackPath = entry.value(QStringLiteral("path")).toString();
        QString activePath = (darkMode() ? darkPath : lightPath).isEmpty()
            ? fallbackPath
            : (darkMode() ? darkPath : lightPath);
        if (QFileInfo(activePath).suffix().compare(QStringLiteral("webp"), Qt::CaseInsensitive) == 0) {
            QString convErr;
            const QString png = convertWebpToCachedPng(activePath, convErr);
            if (!png.isEmpty()) activePath = png;
        }
        const uint8_t modeIdx = tinexus::common::wallpaper_mode_index(norm.toStdString());
        pushWallpaperOverDbus(activePath, modeIdx, isDyn);
    }
    emit toastRequested(QStringLiteral("Wallpaper fit set to %1").arg(norm), false);
}

QString PersonalizationController::accentColor() const {
    const size_t idx = static_cast<size_t>(std::clamp(m_accentIndex, 0, ACCENT_COUNT - 1));
    const auto& sw = tinexus::common::kTinexusAccentSwatches[idx];
    return QString::fromLatin1(darkMode() ? sw.dark.primary : sw.light.primary);
}

QString PersonalizationController::accentBtnText() const {
    const size_t idx = static_cast<size_t>(std::clamp(m_accentIndex, 0, ACCENT_COUNT - 1));
    const auto& sw = tinexus::common::kTinexusAccentSwatches[idx];
    return QString::fromLatin1(darkMode() ? sw.dark.btn_text : sw.light.btn_text);
}

void PersonalizationController::setAccentIndexSilent(int index) {
    if (index >= 0 && index < ACCENT_COUNT && m_accentIndex != index) {
        m_accentIndex = index;
        emit accentIndexChanged();
        emit accentColorChanged();
    }
}

void PersonalizationController::setAccentIndex(int index) {
    if (index >= 0 && index < ACCENT_COUNT && m_accentIndex != index) {
        m_accentIndex = index;
        emit accentIndexChanged();
        emit accentColorChanged();
        const auto& sw = tinexus::common::kTinexusAccentSwatches[static_cast<size_t>(m_accentIndex)];
        emit toastRequested(QStringLiteral("Accent theme set to %1").arg(QString::fromLatin1(sw.name)), false);
        emit settingModified(QStringLiteral("accent_index"), index);
        emit settingModified(QStringLiteral("accent_color"), accentColor());
    }
}

namespace {
QString normalizeThemeModeName(const QString& mode) {
    const QString low = mode.trimmed().toLower();
    if (low == QLatin1String("light")) return QStringLiteral("Light");
    if (low == QLatin1String("dark")) return QStringLiteral("Dark");
    if (low == QLatin1String("auto")) return QStringLiteral("Auto");
    return mode.trimmed();
}
} // namespace

void PersonalizationController::setThemeModeSilent(const QString& mode) {
    const QString norm = normalizeThemeModeName(mode);
    if (m_themeMode != norm && !norm.isEmpty()) {
        m_themeMode = norm;
        refreshActiveThemeWallpapers();
        emit themeModeChanged();
        emit accentColorChanged();
    }
}

void PersonalizationController::setThemeMode(const QString& mode) {
    const QString norm = normalizeThemeModeName(mode);
    if (m_themeMode != norm && !norm.isEmpty()) {
        m_themeMode = norm;
        refreshActiveThemeWallpapers();
        emit themeModeChanged();
        emit accentColorChanged();
        emit toastRequested(QStringLiteral("Theme mode set to %1").arg(norm), false);
        emit settingModified(QStringLiteral("theme_mode"), norm);
        emit settingModified(QStringLiteral("theme"), norm.toLower());
    }
}

void PersonalizationController::refreshActiveThemeWallpapers() {
    const bool dm = darkMode();
    bool changed = false;
    for (int i = 0; i < m_wallpapers.size(); ++i) {
        QVariantMap map = m_wallpapers[i].toMap();
        if (map.value(QStringLiteral("isDynamic")).toBool()) {
            const QString lightP = map.value(QStringLiteral("lightPath")).toString();
            const QString darkP = map.value(QStringLiteral("darkPath")).toString();
            const QString resolved = dm ? darkP : lightP;
            if (!resolved.isEmpty() && map.value(QStringLiteral("path")).toString() != resolved) {
                map[QStringLiteral("path")] = resolved;
                m_wallpapers[i] = map;
                changed = true;
            }
        }
    }
    if (m_selectedWallpaperIndex >= 0 && m_selectedWallpaperIndex < m_wallpapers.size()) {
        const QVariantMap sel = m_wallpapers[m_selectedWallpaperIndex].toMap();
        m_wallpaperLightPath = sel.value(QStringLiteral("lightPath")).toString();
        m_wallpaperDarkPath = sel.value(QStringLiteral("darkPath")).toString();
    }
    if (changed) {
        emit wallpapersChanged();
    }
}

void PersonalizationController::setSelectedWallpaperIndex(int index) {
    if (index < 0 || index >= m_wallpapers.size()) return;
    const QVariantMap entry = m_wallpapers[index].toMap();
    const bool isDyn = entry.value(QStringLiteral("isDynamic")).toBool();
    const QString lightPath = entry.value(QStringLiteral("lightPath")).toString();
    const QString darkPath = entry.value(QStringLiteral("darkPath")).toString();
    const QString fallbackPath = entry.value(QStringLiteral("path")).toString();
    QString rawActivePath = (darkMode() ? darkPath : lightPath).isEmpty()
        ? fallbackPath
        : (darkMode() ? darkPath : lightPath);

    if (!QFileInfo::exists(rawActivePath)) {
        emit toastRequested(QStringLiteral("Wallpaper file is missing or unreadable"), true);
        return;
    }

    QImageReader check(rawActivePath);
    check.setAutoTransform(true);
    const QSize checkSize = check.size();
    if (!check.canRead() ||
        (checkSize.isValid() && (checkSize.width() <= 0 || checkSize.height() <= 0 ||
                                 checkSize.width() > 16384 || checkSize.height() > 16384))) {
        emit toastRequested(QStringLiteral("Wallpaper image is corrupted or unsupported"), true);
        return;
    }
    if (checkSize.isValid()) {
        check.setScaledSize(checkSize.scaled(64, 64, Qt::KeepAspectRatio));
    }
    if (check.read().isNull()) {
        emit toastRequested(QStringLiteral("Wallpaper image is corrupted or unsupported"), true);
        return;
    }

    QString effectiveLight = !lightPath.isEmpty() ? lightPath : rawActivePath;
    QString effectiveDark = !darkPath.isEmpty() ? darkPath : rawActivePath;
    QString activePath = rawActivePath;

    // Convert .webp directly when selected from scanned folders so tinexus-wallpaper always gets PNG
    if (QFileInfo(activePath).suffix().compare(QStringLiteral("webp"), Qt::CaseInsensitive) == 0) {
        QString convErr;
        const QString converted = convertWebpToCachedPng(activePath, convErr);
        if (converted.isEmpty()) {
            emit toastRequested(convErr, true);
            return;
        }
        activePath = converted;
        if (!isDyn) {
            effectiveLight = converted;
            effectiveDark = converted;
        } else if (darkMode()) {
            effectiveDark = converted;
        } else {
            effectiveLight = converted;
        }
    }

    m_selectedWallpaperIndex = index;
    m_wallpaperLightPath = effectiveLight;
    m_wallpaperDarkPath = effectiveDark;

    tinexus::common::write_current_wallpaper_runtime(activePath.toStdString());

    emit selectedWallpaperIndexChanged();
    emit toastRequested(
        QStringLiteral("Wallpaper applied: %1").arg(entry.value(QStringLiteral("name")).toString()),
        false);
    emit settingModified(QStringLiteral("wallpaper_light_path"), m_wallpaperLightPath);
    emit settingModified(QStringLiteral("wallpaper_dark_path"), m_wallpaperDarkPath);
    emit settingModified(QStringLiteral("selected_wallpaper_idx"), index);
    emit settingModified(QStringLiteral("wallpaper_path"), activePath);
    const uint8_t modeIdx = tinexus::common::wallpaper_mode_index(m_wallpaperMode.toStdString());
    pushWallpaperOverDbus(activePath, modeIdx, isDyn);
}

void PersonalizationController::applyLoadedConfig(int accentIndex, const QString& themeMode,
                                                  const QString& wallpaperPath,
                                                  const QString& wallpaperLightPath,
                                                  const QString& wallpaperDarkPath,
                                                  int wallpaperIndex) {
    if (accentIndex >= 0 && accentIndex < ACCENT_COUNT && m_accentIndex != accentIndex) {
        m_accentIndex = accentIndex;
        emit accentIndexChanged();
        emit accentColorChanged();
    }
    const QString normTheme = normalizeThemeModeName(themeMode);
    if (!normTheme.isEmpty() && m_themeMode != normTheme) {
        m_themeMode = normTheme;
        refreshActiveThemeWallpapers();
        emit themeModeChanged();
        emit accentColorChanged();
    }
    int resolvedIdx = -1;
    const QString lightCanon = wallpaperLightPath.isEmpty() ? QString() : QFileInfo(wallpaperLightPath).canonicalFilePath();
    const QString darkCanon = wallpaperDarkPath.isEmpty() ? QString() : QFileInfo(wallpaperDarkPath).canonicalFilePath();
    const QString targetCanon = wallpaperPath.isEmpty() ? QString() : QFileInfo(wallpaperPath).canonicalFilePath();

    if (!wallpaperLightPath.isEmpty() && !wallpaperDarkPath.isEmpty() && wallpaperLightPath != wallpaperDarkPath) {
        for (int i = 0; i < m_wallpapers.size(); ++i) {
            const QVariantMap wm = m_wallpapers[i].toMap();
            if (!wm.value(QStringLiteral("isDynamic")).toBool()) continue;
            const QString wl = wm.value(QStringLiteral("lightPath")).toString();
            const QString wd = wm.value(QStringLiteral("darkPath")).toString();
            if ((wl == wallpaperLightPath && wd == wallpaperDarkPath) ||
                (!lightCanon.isEmpty() && !darkCanon.isEmpty() &&
                 QFileInfo(wl).canonicalFilePath() == lightCanon &&
                 QFileInfo(wd).canonicalFilePath() == darkCanon)) {
                resolvedIdx = i;
                break;
            }
        }
    }
    if (resolvedIdx < 0 && !wallpaperPath.isEmpty()) {
        for (int i = 0; i < m_wallpapers.size(); ++i) {
            const QVariantMap wm = m_wallpapers[i].toMap();
            const QString wp = wm.value(QStringLiteral("path")).toString();
            const QString wl = wm.value(QStringLiteral("lightPath")).toString();
            const QString wd = wm.value(QStringLiteral("darkPath")).toString();
            if (wp == wallpaperPath || wl == wallpaperPath || wd == wallpaperPath ||
                (!targetCanon.isEmpty() &&
                 (QFileInfo(wp).canonicalFilePath() == targetCanon ||
                  QFileInfo(wl).canonicalFilePath() == targetCanon ||
                  QFileInfo(wd).canonicalFilePath() == targetCanon))) {
                resolvedIdx = i;
                break;
            }
        }
    }
    if (resolvedIdx < 0 && wallpaperIndex >= 0 && wallpaperIndex < m_wallpapers.size()) {
        resolvedIdx = wallpaperIndex;
    }
    if (resolvedIdx >= 0) {
        const QVariantMap sel = m_wallpapers[resolvedIdx].toMap();
        m_wallpaperLightPath = sel.value(QStringLiteral("lightPath")).toString();
        m_wallpaperDarkPath = sel.value(QStringLiteral("darkPath")).toString();
        if (m_selectedWallpaperIndex != resolvedIdx) {
            m_selectedWallpaperIndex = resolvedIdx;
            emit selectedWallpaperIndexChanged();
        }
    } else if (!wallpaperPath.isEmpty()) {
        m_wallpaperLightPath = wallpaperLightPath.isEmpty() ? wallpaperPath : wallpaperLightPath;
        m_wallpaperDarkPath = wallpaperDarkPath.isEmpty() ? wallpaperPath : wallpaperDarkPath;
    }
}

void PersonalizationController::importAndSelectWallpaper(const QUrl& fileUrl) {
    QString srcPath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (srcPath.startsWith(QLatin1String("file://"))) {
        srcPath = QUrl(srcPath).toLocalFile();
    }
    if (srcPath.isEmpty() || !QFileInfo::exists(srcPath)) {
        emit toastRequested(QStringLiteral("Selected wallpaper file does not exist"), true);
        return;
    }

    QFileInfo srcInfo(srcPath);
    const QString ext = srcInfo.suffix().toLower();

    QImageReader validator(srcPath);
    validator.setAutoTransform(true);
    const QSize imgSize = validator.size();
    if (!validator.canRead() ||
        (imgSize.isValid() && (imgSize.width() <= 0 || imgSize.height() <= 0 ||
                               imgSize.width() > 16384 || imgSize.height() > 16384))) {
        emit toastRequested(QStringLiteral("Selected image is corrupted or unsupported"), true);
        return;
    }
    if (ext != QLatin1String("webp")) {
        QImageReader decodeCheck(srcPath);
        decodeCheck.setAutoTransform(true);
        if (imgSize.isValid()) {
            decodeCheck.setScaledSize(imgSize.scaled(64, 64, Qt::KeepAspectRatio));
        }
        if (decodeCheck.read().isNull()) {
            emit toastRequested(QStringLiteral("Selected image is corrupted or unsupported"), true);
            return;
        }
    }

    const QString destDir = resolveWallpaperDataDir();
    if (destDir.isEmpty()) {
        emit toastRequested(QStringLiteral("Unable to determine user data directory"), true);
        return;
    }
    QDir().mkpath(destDir);

    QString destPath;

    if (ext == QLatin1String("webp")) {
        // stb_image inside tinexus-wallpaper supports PNG/JPG/BMP/TGA — convert WebP to PNG cleanly
        QImage img = validator.read();
        if (img.isNull()) {
            emit toastRequested(QStringLiteral("Could not decode WebP image"), true);
            return;
        }
        destPath = uniqueImportDestPath(destDir, srcInfo.completeBaseName(), QStringLiteral("png"), QString());
        if (!img.save(destPath, "PNG")) {
            emit toastRequested(QStringLiteral("Failed to save wallpaper to local library"), true);
            return;
        }
    } else {
        destPath = uniqueImportDestPath(destDir, srcInfo.completeBaseName(), srcInfo.suffix(), srcPath);
        if (QFileInfo(srcPath).canonicalFilePath() != QFileInfo(destPath).canonicalFilePath() &&
            !QFileInfo::exists(destPath)) {
            if (!QFile::copy(srcPath, destPath)) {
                emit toastRequested(QStringLiteral("Failed to copy wallpaper image"), true);
                return;
            }
        }
    }

    scanWallpapers();
    const QString targetCanon = QFileInfo(destPath).canonicalFilePath();
    for (int i = 0; i < m_wallpapers.size(); ++i) {
        const QVariantMap wm = m_wallpapers[i].toMap();
        const QString wp = wm.value(QStringLiteral("path")).toString();
        const QString wl = wm.value(QStringLiteral("lightPath")).toString();
        const QString wd = wm.value(QStringLiteral("darkPath")).toString();
        if (wp == destPath || wl == destPath || wd == destPath ||
            (!targetCanon.isEmpty() &&
             (QFileInfo(wp).canonicalFilePath() == targetCanon ||
              QFileInfo(wl).canonicalFilePath() == targetCanon ||
              QFileInfo(wd).canonicalFilePath() == targetCanon))) {
            // Custom user photo imports remain static across Light/Dark theme toggles
            if (wm.value(QStringLiteral("isDynamic")).toBool()) {
                QVariantMap staticEntry;
                staticEntry[QStringLiteral("name")] = prettifyWallpaperName(QFileInfo(destPath).completeBaseName());
                staticEntry[QStringLiteral("path")] = destPath;
                staticEntry[QStringLiteral("lightPath")] = destPath;
                staticEntry[QStringLiteral("darkPath")] = destPath;
                staticEntry[QStringLiteral("isDynamic")] = false;
                staticEntry[QStringLiteral("previewColor")] = QStringLiteral("#1f2937");
                m_wallpapers.append(staticEntry);
                emit wallpapersChanged();
                setSelectedWallpaperIndex(static_cast<int>(m_wallpapers.size()) - 1);
                return;
            }
            setSelectedWallpaperIndex(i);
            return;
        }
    }
    emit toastRequested(QStringLiteral("Added wallpaper to library"), false);
}

void PersonalizationController::populatePickerPlaces() {
    m_pickerPlaces.clear();
    auto addPlace = [&](const QString& label, const QString& icon, const QString& path) {
        if (!path.isEmpty() && QFileInfo::exists(path) && QFileInfo(path).isDir()) {
            QVariantMap p;
            p[QStringLiteral("label")] = label;
            p[QStringLiteral("icon")] = icon;
            p[QStringLiteral("path")] = QDir(path).canonicalPath();
            m_pickerPlaces.append(p);
        }
    };
    const QString homeDir = QDir::homePath();
    addPlace(QStringLiteral("Pictures"), QStringLiteral("folder-pictures"),
             QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    addPlace(QStringLiteral("Downloads"), QStringLiteral("folder-download"),
             QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    addPlace(QStringLiteral("Home"), QStringLiteral("user-home"), homeDir);
    addPlace(QStringLiteral("Wallpapers"), QStringLiteral("preferences-desktop-wallpaper"),
             QStringLiteral("/usr/share/tinexus/wallpapers"));
    if (m_pickerPlaces.isEmpty()) {
        addPlace(QStringLiteral("Wallpapers"), QStringLiteral("preferences-desktop-wallpaper"),
                 QStringLiteral("assets/wallpaper"));
    }
}

void PersonalizationController::openPickerDir(const QString& path) {
    QDir dir(path);
    if (!dir.exists() || !dir.isReadable()) {
        dir = QDir(QDir::homePath());
    }
    const QString canonical = dir.canonicalPath().isEmpty() ? dir.absolutePath() : dir.canonicalPath();
    m_pickerCurrentDir = canonical;
    m_pickerDirName = dir.dirName().isEmpty() ? QStringLiteral("/") : dir.dirName();
    m_pickerCanGoUp = (canonical != QStringLiteral("/"));

    m_pickerEntries.clear();
    const QFileInfoList dirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable,
                                                 QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& fi : dirs) {
        QVariantMap item;
        item[QStringLiteral("name")] = fi.fileName();
        item[QStringLiteral("path")] = fi.absoluteFilePath();
        item[QStringLiteral("isDir")] = true;
        item[QStringLiteral("sizeText")] = QStringLiteral("Folder");
        m_pickerEntries.append(item);
    }

    const QStringList imgFilters = {
        QStringLiteral("*.png"), QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"), QStringLiteral("*.webp"),
        QStringLiteral("*.bmp")
    };
    const QFileInfoList files = dir.entryInfoList(imgFilters, QDir::Files | QDir::Readable,
                                                  QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& fi : files) {
        QVariantMap item;
        item[QStringLiteral("name")] = fi.fileName();
        item[QStringLiteral("path")] = fi.absoluteFilePath();
        item[QStringLiteral("isDir")] = false;
        item[QStringLiteral("sizeText")] = formatFileSize(fi.size());
        m_pickerEntries.append(item);
    }
    emit wallpaperPickerChanged();
}

void PersonalizationController::goPickerUp() {
    if (m_pickerCurrentDir.isEmpty()) return;
    QDir dir(m_pickerCurrentDir);
    if (dir.cdUp()) {
        openPickerDir(dir.absolutePath());
    }
}

void PersonalizationController::selectPickerFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        emit toastRequested(QStringLiteral("Cannot decode selected image file."), true);
        return;
    }
    const QSize imgSize = reader.size();
    if (imgSize.isValid() && imgSize.width() > 0 && imgSize.height() > 0) {
        reader.setScaledSize(imgSize.scaled(64, 64, Qt::KeepAspectRatio));
    }
    if (reader.read().isNull()) {
        emit toastRequested(QStringLiteral("Cannot decode selected image file."), true);
        return;
    }
    m_wallpaperPickerOpen = false;
    emit wallpaperPickerChanged();
    importAndSelectWallpaper(QUrl::fromLocalFile(path));
}

void PersonalizationController::closeWallpaperPicker() {
    if (m_wallpaperPickerOpen) {
        m_wallpaperPickerOpen = false;
        emit wallpaperPickerChanged();
    }
}

void PersonalizationController::pickWallpaperFile() {
    populatePickerPlaces();
    QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (startDir.isEmpty() || !QFileInfo::exists(startDir)) {
        startDir = QDir::homePath();
    }
    if (startDir.isEmpty() || !QFileInfo::exists(startDir)) {
        startDir = QStringLiteral("/usr/share/tinexus/wallpapers");
    }
    openPickerDir(startDir);
    m_wallpaperPickerOpen = true;
    emit wallpaperPickerChanged();
}

void PersonalizationController::scanWallpapers() {
    m_wallpapers.clear();
    std::unordered_set<std::string> seenNames;
    const QString dataHome = QString::fromLocal8Bit(
        std::getenv("XDG_DATA_HOME") ? std::getenv("XDG_DATA_HOME") : "");
    const QString homeDir = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
    const QString localWallDir = !dataHome.isEmpty()
        ? (dataHome + QStringLiteral("/tinexus/wallpapers"))
        : (!homeDir.isEmpty() ? (homeDir + QStringLiteral("/.local/share/tinexus/wallpapers")) : QString());

    QStringList searchDirs;
    if (!localWallDir.isEmpty()) searchDirs << localWallDir;
    if (!homeDir.isEmpty()) {
        searchDirs << (homeDir + QStringLiteral("/Pictures/Wallpapers"))
                   << (homeDir + QStringLiteral("/Pictures"));
    }
    searchDirs << QStringLiteral("/usr/share/tinexus/wallpapers")
               << QStringLiteral("/usr/share/backgrounds")
               << QStringLiteral("assets/wallpaper");
    const QStringList filters = {
        QStringLiteral("*.png"), QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"), QStringLiteral("*.webp"),
        QStringLiteral("*.bmp")
    };
    const char* fallbackColors[] = {"#0f2f2e", "#18223c", "#121b2d", "#4a1d36", "#1f2937"};

    struct DiscoveredFile {
        QString baseName;
        QString absPath;
        QString pairSlug;
        bool isLight{false};
        bool isDark{false};
    };

    struct PairAccum {
        QString slug;
        QString lightPath;
        QString darkPath;
    };

    std::vector<PairAccum> pairOrder;
    std::unordered_map<std::string, size_t> pairIndexBySlug;
    std::vector<DiscoveredFile> singles;

    auto extractPairRole = [](const QString& base, QString& slugOut, bool& isLightOut, bool& isDarkOut) {
        isLightOut = false;
        isDarkOut = false;
        if (base.endsWith(QStringLiteral("-light"), Qt::CaseInsensitive) ||
            base.endsWith(QStringLiteral("_light"), Qt::CaseInsensitive)) {
            slugOut = base.left(base.size() - 6);
            isLightOut = true;
            return;
        }
        if (base.endsWith(QStringLiteral("-dark"), Qt::CaseInsensitive) ||
            base.endsWith(QStringLiteral("_dark"), Qt::CaseInsensitive)) {
            slugOut = base.left(base.size() - 5);
            isDarkOut = true;
            return;
        }
        slugOut = base;
    };

    for (const QString& dirPath : searchDirs) {
        QDir d(dirPath);
        if (!d.exists()) continue;
        const QFileInfoList entries = d.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& fi : entries) {
            if (fi.fileName().compare(QStringLiteral("default.png"), Qt::CaseInsensitive) == 0) continue;
            const std::string key = fi.fileName().toLower().toStdString();
            if (!seenNames.insert(key).second) continue;

            DiscoveredFile df;
            df.baseName = fi.completeBaseName();
            df.absPath = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
            extractPairRole(df.baseName, df.pairSlug, df.isLight, df.isDark);

            if ((df.isLight || df.isDark) && !df.pairSlug.isEmpty()) {
                const std::string slugKey = df.pairSlug.toLower().toStdString();
                auto it = pairIndexBySlug.find(slugKey);
                if (it == pairIndexBySlug.end()) {
                    pairIndexBySlug[slugKey] = pairOrder.size();
                    PairAccum acc;
                    acc.slug = df.pairSlug;
                    if (df.isLight) acc.lightPath = df.absPath;
                    else acc.darkPath = df.absPath;
                    pairOrder.push_back(acc);
                } else {
                    PairAccum& acc = pairOrder[it->second];
                    if (df.isLight && acc.lightPath.isEmpty()) acc.lightPath = df.absPath;
                    if (df.isDark && acc.darkPath.isEmpty()) acc.darkPath = df.absPath;
                }
            } else {
                singles.push_back(df);
            }
        }
    }

    const bool dm = darkMode();
    int colorIdx = 0;

    // Sort complete dynamic pairs so tinexus-glass appears first (default), then tinexus-lake, then remaining pairs
    std::stable_sort(pairOrder.begin(), pairOrder.end(), [](const PairAccum& a, const PairAccum& b) {
        auto rank = [](const QString& s) {
            const QString low = s.toLower();
            if (low == QLatin1String("tinexus-glass")) return 0;
            if (low == QLatin1String("tinexus-lake")) return 1;
            return 2;
        };
        const int ra = rank(a.slug);
        const int rb = rank(b.slug);
        if (ra != rb) return ra < rb;
        return a.slug.compare(b.slug, Qt::CaseInsensitive) < 0;
    });

    for (const auto& pair : pairOrder) {
        if (!pair.lightPath.isEmpty() && !pair.darkPath.isEmpty()) {
            QVariantMap map;
            map[QStringLiteral("name")] = prettifyWallpaperName(pair.slug);
            map[QStringLiteral("lightPath")] = pair.lightPath;
            map[QStringLiteral("darkPath")] = pair.darkPath;
            map[QStringLiteral("path")] = dm ? pair.darkPath : pair.lightPath;
            map[QStringLiteral("isDynamic")] = true;
            map[QStringLiteral("previewColor")] = QString::fromLatin1(fallbackColors[colorIdx % 5]);
            ++colorIdx;
            m_wallpapers.append(map);
        } else {
            const QString onlyPath = !pair.lightPath.isEmpty() ? pair.lightPath : pair.darkPath;
            DiscoveredFile df;
            df.baseName = QFileInfo(onlyPath).completeBaseName();
            df.absPath = onlyPath;
            singles.push_back(df);
        }
    }

    for (const auto& df : singles) {
        QVariantMap map;
        map[QStringLiteral("name")] = prettifyWallpaperName(df.baseName);
        map[QStringLiteral("path")] = df.absPath;
        map[QStringLiteral("lightPath")] = df.absPath;
        map[QStringLiteral("darkPath")] = df.absPath;
        map[QStringLiteral("isDynamic")] = false;
        map[QStringLiteral("previewColor")] = QString::fromLatin1(fallbackColors[colorIdx % 5]);
        ++colorIdx;
        m_wallpapers.append(map);
    }

    if (m_wallpapers.isEmpty()) {
        QVariantMap glass;
        glass[QStringLiteral("name")] = QStringLiteral("Tinexus Glass");
        glass[QStringLiteral("lightPath")] = QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-glass-light.png");
        glass[QStringLiteral("darkPath")] = QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-glass-dark.png");
        glass[QStringLiteral("path")] = dm
            ? QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-glass-dark.png")
            : QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-glass-light.png");
        glass[QStringLiteral("isDynamic")] = true;
        glass[QStringLiteral("previewColor")] = QStringLiteral("#18223c");
        m_wallpapers.append(glass);

        QVariantMap lake;
        lake[QStringLiteral("name")] = QStringLiteral("Tinexus Lake");
        lake[QStringLiteral("lightPath")] = QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-lake-light.png");
        lake[QStringLiteral("darkPath")] = QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-lake-dark.png");
        lake[QStringLiteral("path")] = dm
            ? QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-lake-dark.png")
            : QStringLiteral("/usr/share/tinexus/wallpapers/tinexus-lake-light.png");
        lake[QStringLiteral("isDynamic")] = true;
        lake[QStringLiteral("previewColor")] = QStringLiteral("#121b2d");
        m_wallpapers.append(lake);
    }

    if (m_selectedWallpaperIndex >= 0 && m_selectedWallpaperIndex < m_wallpapers.size()) {
        const QVariantMap sel = m_wallpapers[m_selectedWallpaperIndex].toMap();
        m_wallpaperLightPath = sel.value(QStringLiteral("lightPath")).toString();
        m_wallpaperDarkPath = sel.value(QStringLiteral("darkPath")).toString();
    }

    emit wallpapersChanged();
}

} // namespace tinexus::settings_ui
