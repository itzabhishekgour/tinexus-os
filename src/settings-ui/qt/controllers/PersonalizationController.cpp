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

void pushWallpaperOverDbus(const QString& path) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    auto sendCall = [&](const QString& svc, const QString& objPath, const QString& iface) {
        QDBusMessage msg = QDBusMessage::createMethodCall(svc, objPath, iface, QStringLiteral("SetWallpaper"));
        msg << path << static_cast<uchar>(0) << false << static_cast<ushort>(500);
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
        emit themeModeChanged();
        emit accentColorChanged();
    }
}

void PersonalizationController::setThemeMode(const QString& mode) {
    if (m_themeMode != mode && !mode.isEmpty()) {
        m_themeMode = mode;
        emit themeModeChanged();
        emit accentColorChanged();
        emit toastRequested(QStringLiteral("Theme mode set to %1").arg(mode), false);
        emit settingModified(QStringLiteral("theme_mode"), mode);
        emit settingModified(QStringLiteral("theme"), mode.toLower());
    }
}

void PersonalizationController::setSelectedWallpaperIndex(int index) {
    if (index >= 0 && index < m_wallpapers.size() && m_selectedWallpaperIndex != index) {
        m_selectedWallpaperIndex = index;
        QString path = m_wallpapers[index].toMap().value(QStringLiteral("path")).toString();

        std::string wall_path = tinexus::common::RuntimePaths::get_runtime_dir() + "/current_wallpaper";
        QFile curWall(QString::fromStdString(wall_path));
        if (curWall.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            curWall.write((path + QLatin1Char('\n')).toUtf8());
            curWall.flush();
            curWall.close();
        }

        emit selectedWallpaperIndexChanged();
        emit toastRequested(QStringLiteral("Wallpaper applied: %1").arg(m_wallpapers[index].toMap().value(QStringLiteral("name")).toString()), false);
        emit settingModified(QStringLiteral("selected_wallpaper_idx"), index);
        emit settingModified(QStringLiteral("wallpaper_path"), path);
        // SettingsDaemon::SetValue("wallpaper_path") already invokes SetWallpaper; call directly as fallback only if needed
        pushWallpaperOverDbus(path);
    }
}

void PersonalizationController::applyLoadedConfig(int accentIndex, const QString& themeMode,
                                                  const QString& wallpaperPath, int wallpaperIndex) {
    if (accentIndex >= 0 && accentIndex < ACCENT_COUNT && m_accentIndex != accentIndex) {
        m_accentIndex = accentIndex;
        emit accentIndexChanged();
        emit accentColorChanged();
    }
    if (!themeMode.isEmpty() && m_themeMode != themeMode) {
        m_themeMode = themeMode;
        emit themeModeChanged();
        emit accentColorChanged();
    }
    int resolvedIdx = -1;
    if (!wallpaperPath.isEmpty()) {
        const QString targetCanon = QFileInfo(wallpaperPath).canonicalFilePath();
        for (int i = 0; i < m_wallpapers.size(); ++i) {
            const QString wp = m_wallpapers[i].toMap().value(QStringLiteral("path")).toString();
            if (wp == wallpaperPath || (!targetCanon.isEmpty() && QFileInfo(wp).canonicalFilePath() == targetCanon)) {
                resolvedIdx = i;
                break;
            }
        }
    }
    if (resolvedIdx < 0 && wallpaperIndex >= 0 && wallpaperIndex < m_wallpapers.size()) {
        resolvedIdx = wallpaperIndex;
    }
    if (resolvedIdx >= 0 && m_selectedWallpaperIndex != resolvedIdx) {
        m_selectedWallpaperIndex = resolvedIdx;
        emit selectedWallpaperIndexChanged();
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
        const QString wp = m_wallpapers[i].toMap().value(QStringLiteral("path")).toString();
        if (wp == destPath || (!targetCanon.isEmpty() && QFileInfo(wp).canonicalFilePath() == targetCanon)) {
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
        QStringLiteral("/usr/share/backgrounds"),
        QStringLiteral("/workspace/assets/wallpaper"),
    };
    const QStringList filters = {
        QStringLiteral("*.png"), QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"), QStringLiteral("*.webp")
    };
    const char* fallbackColors[] = {"#0f2f2e", "#18223c", "#121b2d", "#4a1d36", "#1f2937"};

    int colorIdx = 0;
    for (const QString& dirPath : searchDirs) {
        QDir d(dirPath);
        if (!d.exists()) continue;
        const QFileInfoList entries = d.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& fi : entries) {
            if (fi.fileName() == QStringLiteral("default.png") && seenNames.count("emerald-matrix.png")) continue;
            const std::string key = fi.fileName().toLower().toStdString();
            if (!seenNames.insert(key).second) continue;

            QVariantMap map;
            map[QStringLiteral("name")] = prettifyWallpaperName(fi.completeBaseName());
            map[QStringLiteral("path")] = fi.absoluteFilePath();
            map[QStringLiteral("previewColor")] = QString::fromLatin1(fallbackColors[colorIdx % 5]);
            ++colorIdx;
            m_wallpapers.append(map);
        }
    }

    if (m_wallpapers.isEmpty()) {
        const struct WallDef { const char* name; const char* fileName; const char* color; } defaults[] = {
            {"Emerald Matrix", "emerald-matrix.png", "#0f2f2e"},
            {"Tinexus Default", "tinexus-default.jpg", "#18223c"},
            {"Tinexus OS Primary", "tinexus-os-primary.jpg", "#121b2d"},
            {"Sunset Gradient", "sunset-gradient.png", "#4a1d36"}
        };
        for (const auto& w : defaults) {
            QVariantMap map;
            map[QStringLiteral("name")] = QString::fromLatin1(w.name);
            map[QStringLiteral("path")] = QStringLiteral("/usr/share/backgrounds/") + QString::fromLatin1(w.fileName);
            map[QStringLiteral("previewColor")] = QString::fromLatin1(w.color);
            m_wallpapers.append(map);
        }
    }

    emit wallpapersChanged();
}

} // namespace tinexus::settings_ui
