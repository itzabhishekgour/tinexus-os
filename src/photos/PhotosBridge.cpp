// SPDX-License-Identifier: GPL-2.0-or-later
#include "PhotosBridge.hpp"

#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/RuntimePaths.hpp>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QSaveFile>
#include <QSize>
#include <QStandardPaths>
#include <algorithm>

namespace tinexus::photos {

namespace {
const QStringList& supportedImageFilters() {
    static const QStringList kFilters = {
        QStringLiteral("*.png"),  QStringLiteral("*.jpg"),  QStringLiteral("*.jpeg"),
        QStringLiteral("*.webp"), QStringLiteral("*.bmp"),  QStringLiteral("*.svg"),
        QStringLiteral("*.gif")
    };
    return kFilters;
}
} // namespace

PhotosBridge::PhotosBridge(QObject* parent)
    : QObject(parent)
{
    loadThemeConfig();
    const QString cfgPath = QString::fromStdString(tinexus::common::settings_toml_path());
    if (QFileInfo::exists(cfgPath)) {
        m_settingsWatcher.addPath(cfgPath);
    }
    const QString cfgDir = QFileInfo(cfgPath).absolutePath();
    if (QDir(cfgDir).exists()) {
        m_settingsWatcher.addPath(cfgDir);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged,
            this, [this, cfgPath](const QString&) {
                if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
                    m_settingsWatcher.addPath(cfgPath);
                }
                loadThemeConfig();
            });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged,
            this, [this, cfgPath](const QString&) {
                if (QFileInfo::exists(cfgPath) && !m_settingsWatcher.files().contains(cfgPath)) {
                    m_settingsWatcher.addPath(cfgPath);
                }
                loadThemeConfig();
            });

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        const QString primarySvc = tinexus::common::dbus::qservice::Settings();
        const QString primaryPath = tinexus::common::dbus::qpath::Settings();
        const QString primaryIface = tinexus::common::dbus::qinterface::Settings();
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ThemeChanged"), this, SLOT(loadThemeConfig()));
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ConfigChanged"), this, SLOT(loadThemeConfig()));
        const QString legacySvc = tinexus::common::dbus::qservice::legacy::Settings();
        const QString legacyPath = tinexus::common::dbus::qpath::legacy::Settings();
        const QString legacyIface = tinexus::common::dbus::qinterface::legacy::Settings();
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ThemeChanged"), this, SLOT(loadThemeConfig()));
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ConfigChanged"), this, SLOT(loadThemeConfig()));
    }
}

void PhotosBridge::loadThemeConfig() {
    const auto st = tinexus::common::load_appearance_settings();
    const QString newAccent = QString::fromStdString(st.accent_color);
    const int newIndex = st.accent_index;
    const QString newBtnText = QString::fromStdString(st.accent_btn_text);
    const bool newDark = st.dark_mode;
    if (newAccent != m_accentColor || newIndex != m_accentIndex ||
        newBtnText != m_accentBtnText || newDark != m_darkMode) {
        m_accentColor = newAccent;
        m_accentIndex = newIndex;
        m_accentBtnText = newBtnText;
        m_darkMode = newDark;
        emit themeChanged();
    }
}

QUrl PhotosBridge::currentImageUrl() const {
    if (m_currentPath.isEmpty()) return {};
    return QUrl::fromLocalFile(m_currentPath);
}

QString PhotosBridge::fileName() const {
    if (m_currentPath.isEmpty()) return QStringLiteral("Tinexus Photos");
    return QFileInfo(m_currentPath).fileName();
}

QString PhotosBridge::formatBytes(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

void PhotosBridge::setStatus(const QString& msg) {
    m_statusMessage = msg;
    emit statusMessageChanged();
}

void PhotosBridge::scanFolder(const QString& targetFile) {
    QFileInfo fi(targetFile);
    QDir dir = fi.dir();
    const QFileInfoList entries = dir.entryInfoList(
        supportedImageFilters(),
        QDir::Files | QDir::Readable,
        QDir::Name | QDir::IgnoreCase);

    m_folderImages.clear();
    m_currentIndex = -1;
    const QString absTarget = fi.absoluteFilePath();
    for (int i = 0; i < entries.size(); ++i) {
        const QString p = entries.at(i).absoluteFilePath();
        m_folderImages.append(p);
        if (p == absTarget) {
            m_currentIndex = i;
        }
    }
    if (m_currentIndex < 0 && QFileInfo::exists(absTarget)) {
        m_folderImages.prepend(absTarget);
        m_currentIndex = 0;
    }
}

void PhotosBridge::readImageMetadata(const QString& path) {
    QFileInfo fi(path);
    m_fileSizeStr = fi.exists() ? formatBytes(fi.size()) : QString();

    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QByteArray fmt = reader.format();
    m_formatStr = fmt.isEmpty() ? fi.suffix().toUpper() : QString::fromLatin1(fmt).toUpper();

    QSize sz = reader.size();
    if (!sz.isValid()) {
        const QImage img = reader.read();
        if (!img.isNull()) {
            sz = img.size();
        }
    }
    if (sz.isValid()) {
        const QImageIOHandler::Transformations xform = reader.transformation();
        const bool swapped = (xform & QImageIOHandler::TransformationRotate90) != 0 ||
                             (xform & QImageIOHandler::TransformationRotate270) != 0;
        m_imageWidth = swapped ? sz.height() : sz.width();
        m_imageHeight = swapped ? sz.width() : sz.height();
    } else {
        m_imageWidth = 0;
        m_imageHeight = 0;
    }
}

bool PhotosBridge::openImage(const QString& path) {
    if (path.trimmed().isEmpty()) return false;
    QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        setStatus(QStringLiteral("Image not found"));
        return false;
    }
    const QString absPath = fi.absoluteFilePath();
    scanFolder(absPath);
    m_currentPath = absPath;
    m_rotationAngle = 0;
    readImageMetadata(absPath);
    setStatus(QString());
    emit transformChanged();
    emit imageChanged();
    return true;
}

void PhotosBridge::openFileDialog() {
    QString startDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (startDir.isEmpty()) startDir = QDir::homePath();
    if (!m_currentPath.isEmpty()) {
        startDir = QFileInfo(m_currentPath).absolutePath();
    }
    const QString chosen = QFileDialog::getOpenFileName(
        nullptr,
        QStringLiteral("Open Image"),
        startDir,
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp *.svg *.gif);;All Files (*)"));
    if (!chosen.isEmpty()) {
        openImage(chosen);
    }
}

void PhotosBridge::nextImage() {
    if (m_folderImages.size() <= 1 || m_currentIndex < 0) return;
    m_currentIndex = static_cast<int>((m_currentIndex + 1) % m_folderImages.size());
    m_currentPath = m_folderImages.at(m_currentIndex);
    m_rotationAngle = 0;
    readImageMetadata(m_currentPath);
    setStatus(QString());
    emit transformChanged();
    emit imageChanged();
}

void PhotosBridge::prevImage() {
    if (m_folderImages.size() <= 1 || m_currentIndex < 0) return;
    m_currentIndex = static_cast<int>((m_currentIndex - 1 + m_folderImages.size()) % m_folderImages.size());
    m_currentPath = m_folderImages.at(m_currentIndex);
    m_rotationAngle = 0;
    readImageMetadata(m_currentPath);
    setStatus(QString());
    emit transformChanged();
    emit imageChanged();
}

void PhotosBridge::rotateLeft() {
    m_rotationAngle -= 90;
    emit transformChanged();
}

void PhotosBridge::rotateRight() {
    m_rotationAngle += 90;
    emit transformChanged();
}

bool PhotosBridge::setAsWallpaper() {
    if (m_currentPath.isEmpty() || !QFileInfo::exists(m_currentPath)) {
        setStatus(QStringLiteral("No image selected"));
        return false;
    }

    QImageReader reader(m_currentPath);
    reader.setAutoTransform(true);
    const QSize imgSize = reader.size();
    if (!reader.canRead() ||
        (imgSize.isValid() && (imgSize.width() <= 0 || imgSize.height() <= 0 ||
                               imgSize.width() > 16384 || imgSize.height() > 16384))) {
        setStatus(QStringLiteral("Image is corrupted or unsupported"));
        return false;
    }
    if (QFileInfo(m_currentPath).suffix().compare(QStringLiteral("webp"), Qt::CaseInsensitive) != 0) {
        QImageReader decodeCheck(m_currentPath);
        decodeCheck.setAutoTransform(true);
        if (imgSize.isValid()) decodeCheck.setScaledSize(imgSize.scaled(64, 64, Qt::KeepAspectRatio));
        if (decodeCheck.read().isNull()) {
            setStatus(QStringLiteral("Image is corrupted or unsupported"));
            return false;
        }
    }

    QString targetPath = m_currentPath;
    if (QFileInfo(m_currentPath).suffix().compare(QStringLiteral("webp"), Qt::CaseInsensitive) == 0) {
        QImage img = reader.read();
        if (img.isNull()) {
            setStatus(QStringLiteral("Could not decode WebP image"));
            return false;
        }
        const QString cacheEnv = QString::fromLocal8Bit(
            std::getenv("XDG_CACHE_HOME") ? std::getenv("XDG_CACHE_HOME") : "");
        const QString homeDir = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
        const QString cacheDir = (!cacheEnv.isEmpty() ? cacheEnv : (homeDir + QStringLiteral("/.cache")))
                               + QStringLiteral("/tinexus/wallpaper-webp");
        QDir().mkpath(cacheDir);
        const QFileInfo fi(m_currentPath);
        const QString key = QString::fromLatin1(
            QString(fi.canonicalFilePath() + QLatin1Char('|') +
                    QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|') +
                    QString::number(fi.size())).toUtf8().toHex().right(24));
        const QString outPath = cacheDir + QLatin1Char('/') + fi.completeBaseName() + QLatin1Char('_') + key + QStringLiteral(".png");
        if (!QFileInfo::exists(outPath)) {
            const QString tmpPath = outPath + QStringLiteral(".tmp");
            if (!img.save(tmpPath, "PNG")) {
                QFile::remove(tmpPath);
                setStatus(QStringLiteral("Failed to convert WebP wallpaper"));
                return false;
            }
            QFile::remove(outPath);
            if (!QFile::rename(tmpPath, outPath)) {
                QFile::remove(tmpPath);
                setStatus(QStringLiteral("Failed to save converted wallpaper"));
                return false;
            }
        }
        targetPath = outPath;
    }

    const auto appState = tinexus::common::load_appearance_settings();
    const uint8_t modeIdx = tinexus::common::wallpaper_mode_index(appState.wallpaper_mode);

    const QString runtimeWall =
        QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir()) +
        QStringLiteral("/current_wallpaper");
    QDir().mkpath(QFileInfo(runtimeWall).absolutePath());
    {
        QSaveFile out(runtimeWall);
        if (out.open(QIODevice::WriteOnly)) {
            out.write((targetPath + QLatin1Char('\n')).toUtf8());
            out.commit();
        }
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        auto sendWall = [&](const QString& svc, const QString& obj, const QString& iface) {
            QDBusMessage msg = QDBusMessage::createMethodCall(svc, obj, iface, QStringLiteral("SetWallpaper"));
            msg << targetPath << static_cast<uchar>(modeIdx) << false << static_cast<ushort>(500);
            bus.send(msg);
        };
        sendWall(tinexus::common::dbus::qservice::Wallpaper(),
                 tinexus::common::dbus::qpath::Wallpaper(),
                 tinexus::common::dbus::qinterface::Wallpaper());
        sendWall(tinexus::common::dbus::qservice::legacy::Wallpaper(),
                 tinexus::common::dbus::qpath::legacy::Wallpaper(),
                 tinexus::common::dbus::qinterface::legacy::Wallpaper());

        auto sendSetting = [&](const QString& key, const QString& val) {
            QDBusMessage setVal = QDBusMessage::createMethodCall(
                tinexus::common::dbus::qservice::Settings(),
                tinexus::common::dbus::qpath::Settings(),
                tinexus::common::dbus::qinterface::Settings(),
                QStringLiteral("SetValue"));
            setVal << key << QVariant::fromValue(QDBusVariant(val));
            bus.send(setVal);
        };
        sendSetting(QStringLiteral("wallpaper_path"), targetPath);
        sendSetting(QStringLiteral("wallpaper_light_path"), targetPath);
        sendSetting(QStringLiteral("wallpaper_dark_path"), targetPath);
    }

    setStatus(QStringLiteral("Wallpaper applied"));
    return true;
}

} // namespace tinexus::photos

#include "moc_PhotosBridge.cpp"
