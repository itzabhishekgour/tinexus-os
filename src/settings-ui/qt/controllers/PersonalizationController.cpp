#include "PersonalizationController.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/logger.hpp>
#include <common/RuntimePaths.hpp>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <algorithm>
#include <unordered_set>

namespace tinexus::settings_ui {

namespace {
constexpr int ACCENT_COUNT = static_cast<int>(tinexus::common::kTinexusAccentSwatches.size());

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

void pushWallpaperOverDbus(const QString& path, bool isDynamic) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    auto sendCall = [&](const QString& svc, const QString& objPath, const QString& iface) {
        QDBusMessage msg = QDBusMessage::createMethodCall(svc, objPath, iface, QStringLiteral("SetWallpaper"));
        msg << path << static_cast<uchar>(0) << isDynamic << static_cast<ushort>(250);
        bus.send(msg);
    };
    sendCall(tinexus::common::dbus::qservice::Wallpaper(),
             tinexus::common::dbus::qpath::Wallpaper(),
             tinexus::common::dbus::qinterface::Wallpaper());
    sendCall(tinexus::common::dbus::qservice::legacy::Wallpaper(),
             tinexus::common::dbus::qpath::legacy::Wallpaper(),
             tinexus::common::dbus::qinterface::legacy::Wallpaper());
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

void PersonalizationController::setThemeModeSilent(const QString& mode) {
    if (m_themeMode != mode && !mode.isEmpty()) {
        m_themeMode = mode;
        refreshActiveThemeWallpapers();
        emit themeModeChanged();
        emit accentColorChanged();
    }
}

void PersonalizationController::setThemeMode(const QString& mode) {
    if (m_themeMode != mode && !mode.isEmpty()) {
        m_themeMode = mode;
        refreshActiveThemeWallpapers();
        emit themeModeChanged();
        emit accentColorChanged();
        emit toastRequested(QStringLiteral("Theme mode set to %1").arg(mode), false);
        emit settingModified(QStringLiteral("theme_mode"), mode);
        emit settingModified(QStringLiteral("theme"), mode.toLower());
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
    if (index >= 0 && index < m_wallpapers.size() && m_selectedWallpaperIndex != index) {
        m_selectedWallpaperIndex = index;
        const QVariantMap entry = m_wallpapers[index].toMap();
        const bool isDyn = entry.value(QStringLiteral("isDynamic")).toBool();
        const QString lightPath = entry.value(QStringLiteral("lightPath")).toString();
        const QString darkPath = entry.value(QStringLiteral("darkPath")).toString();
        const QString fallbackPath = entry.value(QStringLiteral("path")).toString();
        const QString activePath = (darkMode() ? darkPath : lightPath).isEmpty()
            ? fallbackPath
            : (darkMode() ? darkPath : lightPath);

        m_wallpaperLightPath = !lightPath.isEmpty() ? lightPath : activePath;
        m_wallpaperDarkPath = !darkPath.isEmpty() ? darkPath : activePath;

        tinexus::common::write_current_wallpaper_runtime(activePath.toStdString());

        emit selectedWallpaperIndexChanged();
        emit toastRequested(
            QStringLiteral("Wallpaper applied: %1").arg(entry.value(QStringLiteral("name")).toString()),
            false);
        emit settingModified(QStringLiteral("wallpaper_light_path"), m_wallpaperLightPath);
        emit settingModified(QStringLiteral("wallpaper_dark_path"), m_wallpaperDarkPath);
        emit settingModified(QStringLiteral("selected_wallpaper_idx"), index);
        emit settingModified(QStringLiteral("wallpaper_path"), activePath);
        pushWallpaperOverDbus(activePath, isDyn);
    }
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
    if (!themeMode.isEmpty() && m_themeMode != themeMode) {
        m_themeMode = themeMode;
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

    const QString dataHome = QString::fromLocal8Bit(
        std::getenv("XDG_DATA_HOME") ? std::getenv("XDG_DATA_HOME") : "");
    const QString homeDir = QString::fromLocal8Bit(
        std::getenv("HOME") ? std::getenv("HOME") : "/home/tinexus");
    const QString destDir = (!dataHome.isEmpty() ? dataHome : (homeDir + QStringLiteral("/.local/share")))
                          + QStringLiteral("/tinexus/wallpapers");
    QDir().mkpath(destDir);

    QFileInfo srcInfo(srcPath);
    const QString ext = srcInfo.suffix().toLower();
    QString destPath;

    if (ext == QLatin1String("webp")) {
        // stb_image inside tinexus-wallpaper supports PNG/JPG/BMP/TGA — convert WebP to PNG cleanly
        QImage img(srcPath);
        if (img.isNull()) {
            emit toastRequested(QStringLiteral("Could not decode WebP image"), true);
            return;
        }
        destPath = destDir + QLatin1Char('/') + srcInfo.completeBaseName() + QStringLiteral(".png");
        if (!img.save(destPath, "PNG")) {
            emit toastRequested(QStringLiteral("Failed to save wallpaper to local library"), true);
            return;
        }
    } else {
        destPath = destDir + QLatin1Char('/') + srcInfo.fileName();
        if (QFileInfo(srcPath).canonicalFilePath() != QFileInfo(destPath).canonicalFilePath()) {
            QFile::remove(destPath);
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
                staticEntry[QStringLiteral("name")] = prettifyWallpaperName(srcInfo.completeBaseName());
                staticEntry[QStringLiteral("path")] = destPath;
                staticEntry[QStringLiteral("lightPath")] = destPath;
                staticEntry[QStringLiteral("darkPath")] = destPath;
                staticEntry[QStringLiteral("isDynamic")] = false;
                staticEntry[QStringLiteral("previewColor")] = QStringLiteral("#1f2937");
                m_wallpapers.append(staticEntry);
                emit wallpapersChanged();
                m_selectedWallpaperIndex = -1;
                setSelectedWallpaperIndex(static_cast<int>(m_wallpapers.size()) - 1);
                return;
            }
            m_selectedWallpaperIndex = -1; // force apply even if index matches
            setSelectedWallpaperIndex(i);
            return;
        }
    }
    emit toastRequested(QStringLiteral("Added wallpaper to library"), false);
}

void PersonalizationController::pickWallpaperFile() {
    QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (startDir.isEmpty() || !QFileInfo::exists(startDir)) {
        startDir = QDir::homePath();
    }

    // Use Qt's instant non-native Wayland QFileDialog to bypass slow/missing xdg-desktop-portal hangs
    QFileDialog dlg(nullptr, QStringLiteral("Choose Desktop Wallpaper"), startDir,
                    QStringLiteral("Image Files (*.png *.jpg *.jpeg *.webp *.bmp);;All Files (*)"));
    dlg.setOption(QFileDialog::DontUseNativeDialog, true);
    dlg.setFileMode(QFileDialog::ExistingFile);
    const bool isDark = darkMode();
    const QString bgCol = isDark ? QStringLiteral("#191816") : QStringLiteral("#F4F3EF");
    const QString cardCol = isDark ? QStringLiteral("#242320") : QStringLiteral("#FFFFFF");
    const QString textCol = isDark ? QStringLiteral("#F4F2ED") : QStringLiteral("#1A1917");
    const QString borderCol = isDark ? QStringLiteral("#33312D") : QStringLiteral("#DEDCD5");
    const QString btnBg = isDark ? QStringLiteral("#2E2C28") : QStringLiteral("#EAE8E2");
    dlg.setStyleSheet(QStringLiteral(
        "QDialog, QWidget { background-color: %1; color: %3; }"
        "QLineEdit, QTreeView, QListView, QComboBox { background-color: %2; color: %3; border: 1px solid %4; border-radius: 6px; padding: 4px; }"
        "QPushButton { background-color: %5; color: %3; border: 1px solid %4; border-radius: 6px; padding: 6px 14px; }"
        "QPushButton:hover { background-color: %6; color: %7; }"
    ).arg(bgCol, cardCol, textCol, borderCol, btnBg, accentColor(), accentBtnText()));

    if (dlg.exec() == QDialog::Accepted) {
        const QList<QUrl> urls = dlg.selectedUrls();
        if (!urls.isEmpty()) {
            importAndSelectWallpaper(urls.first());
        }
    }
}

void PersonalizationController::scanWallpapers() {
    m_wallpapers.clear();
    std::unordered_set<std::string> seenNames;
    const QString dataHome = QString::fromLocal8Bit(
        std::getenv("XDG_DATA_HOME") ? std::getenv("XDG_DATA_HOME") : "");
    const QString homeDir = QString::fromLocal8Bit(std::getenv("HOME") ? std::getenv("HOME") : "/home/tinexus");
    const QString localWallDir = (!dataHome.isEmpty() ? dataHome : (homeDir + QStringLiteral("/.local/share")))
                               + QStringLiteral("/tinexus/wallpapers");

    const QStringList searchDirs = {
        localWallDir,
        homeDir + QStringLiteral("/Pictures/Wallpapers"),
        homeDir + QStringLiteral("/Pictures"),
        QStringLiteral("/usr/share/tinexus/wallpapers"),
        QStringLiteral("/usr/share/backgrounds"),
        QStringLiteral("assets/wallpaper"),
    };
    const QStringList filters = {
        QStringLiteral("*.png"), QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"), QStringLiteral("*.webp")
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

    // Sort complete dynamic pairs so tinexus-lake appears first, then tinexus-glass, then remaining pairs
    std::stable_sort(pairOrder.begin(), pairOrder.end(), [](const PairAccum& a, const PairAccum& b) {
        auto rank = [](const QString& s) {
            const QString low = s.toLower();
            if (low == QLatin1String("tinexus-lake")) return 0;
            if (low == QLatin1String("tinexus-glass")) return 1;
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

        const struct WallDef { const char* name; const char* fileName; const char* color; } defaults[] = {
            {"Emerald Matrix", "emerald-matrix.png", "#0f2f2e"},
            {"Sunset Gradient", "sunset-gradient.png", "#4a1d36"}
        };
        for (const auto& w : defaults) {
            const QString p = QStringLiteral("/usr/share/tinexus/wallpapers/") + QString::fromLatin1(w.fileName);
            QVariantMap map;
            map[QStringLiteral("name")] = QString::fromLatin1(w.name);
            map[QStringLiteral("path")] = p;
            map[QStringLiteral("lightPath")] = p;
            map[QStringLiteral("darkPath")] = p;
            map[QStringLiteral("isDynamic")] = false;
            map[QStringLiteral("previewColor")] = QString::fromLatin1(w.color);
            m_wallpapers.append(map);
        }
    }

    if (m_selectedWallpaperIndex >= 0 && m_selectedWallpaperIndex < m_wallpapers.size()) {
        const QVariantMap sel = m_wallpapers[m_selectedWallpaperIndex].toMap();
        m_wallpaperLightPath = sel.value(QStringLiteral("lightPath")).toString();
        m_wallpaperDarkPath = sel.value(QStringLiteral("darkPath")).toString();
    }

    emit wallpapersChanged();
}

} // namespace tinexus::settings_ui
