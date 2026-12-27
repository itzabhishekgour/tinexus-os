// SPDX-License-Identifier: GPL-2.0-or-later
#include "PhotosBridge.hpp"

#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/RuntimePaths.hpp>
#include <files/trash_manager.hpp>

#include <QClipboard>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPainter>
#include <QSaveFile>
#include <QSize>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QUrlQuery>
#include <algorithm>
#include <cstdlib>
#include <filesystem>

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
    QUrl url = QUrl::fromLocalFile(m_currentPath);
    const QFileInfo fi(m_currentPath);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("rev"),
                   QStringLiteral("%1_%2_%3")
                       .arg(m_imageRevision)
                       .arg(fi.lastModified().toMSecsSinceEpoch())
                       .arg(fi.size()));
    url.setQuery(q);
    return url;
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

void PhotosBridge::setStatus(const QString& msg, bool isError) {
    m_statusMessage = msg;
    m_statusIsError = isError;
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
    m_imageWidth = 0;
    m_imageHeight = 0;
    m_imageValid = false;
    m_imageError.clear();
    m_isAnimated = false;

    if (!fi.exists() || !fi.isFile() || !fi.isReadable()) {
        m_formatStr.clear();
        m_imageError = QStringLiteral("File is missing or unreadable");
        return;
    }

    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QByteArray fmt = reader.format();
    m_formatStr = fmt.isEmpty() ? fi.suffix().toUpper() : QString::fromLatin1(fmt).toUpper();
    m_isAnimated = (m_formatStr == QStringLiteral("GIF")) && reader.supportsAnimation() && reader.imageCount() > 1;

    if (!reader.canRead()) {
        m_imageError = QStringLiteral("Corrupted or unsupported image format");
        return;
    }

    QSize sz = reader.size();
    const bool hasHeaderSize = sz.isValid() && sz.width() > 0 && sz.height() > 0;
    constexpr qint64 kMaxPixels = 100LL * 1024LL * 1024LL;
    if (hasHeaderSize) {
        if (static_cast<qint64>(sz.width()) * static_cast<qint64>(sz.height()) > kMaxPixels) {
            m_imageError = QStringLiteral("Image exceeds 100 megapixel safety limit");
            return;
        }
        // Only TransformationRotate90 (0x4) represents a pure 90-degree swap in Qt bitmask.
        // Note: TransformationRotate270 is 0x7 (composite bits), so never test it with &.
        const auto xform = reader.transformation();
        const bool is90or270 = (xform == QImageIOHandler::TransformationRotate90 ||
                                xform == QImageIOHandler::TransformationRotate270 ||
                                xform == (QImageIOHandler::TransformationRotate90 | QImageIOHandler::TransformationMirror) ||
                                xform == (QImageIOHandler::TransformationRotate90 | QImageIOHandler::TransformationFlip));
        m_imageWidth = is90or270 ? sz.height() : sz.width();
        m_imageHeight = is90or270 ? sz.width() : sz.height();
        m_imageValid = true;
    } else if (m_formatStr == QStringLiteral("SVG") || fi.suffix().compare(QStringLiteral("svg"), Qt::CaseInsensitive) == 0) {
        QSvgRenderer svg(path);
        if (!svg.isValid()) {
            m_imageError = QStringLiteral("Invalid SVG image");
            return;
        }
        const QSize defSz = svg.defaultSize();
        m_imageWidth = defSz.isValid() ? defSz.width() : 0;
        m_imageHeight = defSz.isValid() ? defSz.height() : 0;
        m_imageValid = true;
    } else {
        // Bound fallback allocation before decoding images with unknown header size
        QImageReader::setAllocationLimit(160);
        const QImage img = reader.read();
        if (img.isNull()) {
            m_imageError = reader.errorString().isEmpty()
                ? QStringLiteral("Could not decode image")
                : reader.errorString();
            return;
        }
        // autoTransform is already applied to img.size(), so do not swap again
        m_imageWidth = img.width();
        m_imageHeight = img.height();
        m_imageValid = true;
    }
}

bool PhotosBridge::openImage(const QString& path) {
    if (path.trimmed().isEmpty()) return false;
    QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        setStatus(QStringLiteral("Image not found"), true);
        return false;
    }
    const QString absPath = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    scanFolder(absPath);
    m_currentPath = absPath;
    ++m_imageRevision;
    m_rotationAngle = 0;
    readImageMetadata(absPath);
    setStatus(m_imageError, !m_imageError.isEmpty());
    emit transformChanged();
    emit imageChanged();
    return m_imageValid;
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
    if (!m_currentPath.isEmpty()) {
        scanFolder(m_currentPath);
    }
    if (m_folderImages.isEmpty()) {
        m_currentPath.clear();
        m_currentIndex = -1;
        emit imageChanged();
        return;
    }
    m_currentIndex = static_cast<int>((m_currentIndex + 1) % m_folderImages.size());
    m_currentPath = m_folderImages.at(m_currentIndex);
    ++m_imageRevision;
    m_rotationAngle = 0;
    readImageMetadata(m_currentPath);
    setStatus(m_imageError, !m_imageError.isEmpty());
    emit transformChanged();
    emit imageChanged();
}

void PhotosBridge::prevImage() {
    if (m_folderImages.size() <= 1 || m_currentIndex < 0) return;
    if (!m_currentPath.isEmpty()) {
        scanFolder(m_currentPath);
    }
    if (m_folderImages.isEmpty()) {
        m_currentPath.clear();
        m_currentIndex = -1;
        emit imageChanged();
        return;
    }
    m_currentIndex = static_cast<int>((m_currentIndex - 1 + m_folderImages.size()) % m_folderImages.size());
    m_currentPath = m_folderImages.at(m_currentIndex);
    ++m_imageRevision;
    m_rotationAngle = 0;
    readImageMetadata(m_currentPath);
    setStatus(m_imageError, !m_imageError.isEmpty());
    emit transformChanged();
    emit imageChanged();
}

void PhotosBridge::rotateLeft() {
    if (!m_imageValid) return;
    m_rotationAngle -= 90;
    emit transformChanged();
}

void PhotosBridge::rotateRight() {
    if (!m_imageValid) return;
    m_rotationAngle += 90;
    emit transformChanged();
}

bool PhotosBridge::setAsWallpaper() {
    if (m_currentPath.isEmpty() || !QFileInfo::exists(m_currentPath)) {
        setStatus(QStringLiteral("No image selected"), true);
        return false;
    }

    const QFileInfo fi(m_currentPath);
    const QString suffix = fi.suffix().toLower();
    const bool isWebp = (suffix == QStringLiteral("webp"));
    const bool isSvg = (suffix == QStringLiteral("svg"));
    constexpr qint64 kMaxWallRgbaBytes = 160LL * 1024LL * 1024LL; // 160 MB RGBA cap

    QString targetPath = m_currentPath;

    if (isSvg) {
        QSvgRenderer svg(m_currentPath);
        if (!svg.isValid()) {
            setStatus(QStringLiteral("Image is corrupted or unsupported"), true);
            return false;
        }
        QSize renderSz = svg.defaultSize();
        if (!renderSz.isValid() || renderSz.width() <= 0 || renderSz.height() <= 0) {
            renderSz = QSize(1920, 1080);
        }
        if (renderSz.width() < 1920 && renderSz.height() < 1080) {
            renderSz = renderSz.scaled(1920, 1080, Qt::KeepAspectRatioByExpanding);
        }
        if (static_cast<qint64>(renderSz.width()) * renderSz.height() * 4 > kMaxWallRgbaBytes) {
            renderSz = renderSz.scaled(4096, 4096, Qt::KeepAspectRatio);
        }
        const QString cacheEnv = QString::fromLocal8Bit(
            std::getenv("XDG_CACHE_HOME") ? std::getenv("XDG_CACHE_HOME") : "");
        const QString homeDir = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
        const QString cacheDir = (!cacheEnv.isEmpty() ? cacheEnv : (homeDir + QStringLiteral("/.cache")))
                               + QStringLiteral("/tinexus/wallpaper-converted");
        QDir().mkpath(cacheDir);
        const QString hashInput = fi.canonicalFilePath() + QLatin1Char('|') +
                                  QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|') +
                                  QString::number(fi.size());
        const QString key = QString::fromLatin1(
            QCryptographicHash::hash(hashInput.toUtf8(), QCryptographicHash::Sha256).toHex());
        const QString outPath = cacheDir + QLatin1Char('/') + key + QStringLiteral(".png");
        if (!QFileInfo::exists(outPath)) {
            QImage img(renderSz, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::black);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            svg.render(&p);
            p.end();
            QSaveFile sf(outPath);
            if (!sf.open(QIODevice::WriteOnly) || !img.save(&sf, "PNG") || !sf.commit()) {
                setStatus(QStringLiteral("Failed to rasterize SVG wallpaper"), true);
                return false;
            }
        }
        targetPath = outPath;
    } else {
        QImageReader reader(m_currentPath);
        reader.setAutoTransform(true);
        const QSize imgSize = reader.size();
        if (!reader.canRead() ||
            (imgSize.isValid() && (imgSize.width() <= 0 || imgSize.height() <= 0 ||
                                   imgSize.width() > 16384 || imgSize.height() > 16384 ||
                                   static_cast<qint64>(imgSize.width()) * imgSize.height() * 4 > kMaxWallRgbaBytes))) {
            setStatus(QStringLiteral("Image is corrupted or exceeds size limit"), true);
            return false;
        }
        if (isWebp) {
            QImageReader::setAllocationLimit(160);
            QImage img = reader.read();
            if (img.isNull()) {
                setStatus(QStringLiteral("Could not decode WebP image"), true);
                return false;
            }
            const QString cacheEnv = QString::fromLocal8Bit(
                std::getenv("XDG_CACHE_HOME") ? std::getenv("XDG_CACHE_HOME") : "");
            const QString homeDir = QString::fromStdString(tinexus::common::RuntimePaths::get_home_dir());
            const QString cacheDir = (!cacheEnv.isEmpty() ? cacheEnv : (homeDir + QStringLiteral("/.cache")))
                                   + QStringLiteral("/tinexus/wallpaper-webp");
            QDir().mkpath(cacheDir);
            const QString hashInput = fi.canonicalFilePath() + QLatin1Char('|') +
                                      QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|') +
                                      QString::number(fi.size());
            const QString key = QString::fromLatin1(
                QCryptographicHash::hash(hashInput.toUtf8(), QCryptographicHash::Sha256).toHex());
            const QString outPath = cacheDir + QLatin1Char('/') + key + QStringLiteral(".png");
            if (!QFileInfo::exists(outPath)) {
                QSaveFile sf(outPath);
                if (!sf.open(QIODevice::WriteOnly) || !img.save(&sf, "PNG") || !sf.commit()) {
                    setStatus(QStringLiteral("Failed to save converted wallpaper"), true);
                    return false;
                }
            }
            targetPath = outPath;
        } else {
            QImageReader decodeCheck(m_currentPath);
            decodeCheck.setAutoTransform(true);
            if (imgSize.isValid()) decodeCheck.setScaledSize(imgSize.scaled(64, 64, Qt::KeepAspectRatio));
            if (decodeCheck.read().isNull()) {
                setStatus(QStringLiteral("Image is corrupted or unsupported"), true);
                return false;
            }
        }
    }

    const auto appState = tinexus::common::load_appearance_settings();
    const uint8_t modeIdx = tinexus::common::wallpaper_mode_index(appState.wallpaper_mode);

    const QString runtimeWall =
        QString::fromStdString(tinexus::common::RuntimePaths::get_runtime_dir()) +
        QStringLiteral("/current_wallpaper");
    QDir().mkpath(QFileInfo(runtimeWall).absolutePath());
    {
        QSaveFile out(runtimeWall);
        if (!out.open(QIODevice::WriteOnly) ||
            out.write((targetPath + QLatin1Char('\n')).toUtf8()) < 0 ||
            !out.commit()) {
            setStatus(QStringLiteral("Failed to save wallpaper state"), true);
            return false;
        }
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    bool appliedAny = false;
    if (bus.isConnected()) {
        auto sendWall = [&](const QString& svc, const QString& obj, const QString& iface) -> bool {
            QDBusMessage msg = QDBusMessage::createMethodCall(svc, obj, iface, QStringLiteral("SetWallpaper"));
            msg << targetPath << static_cast<uchar>(modeIdx) << false << static_cast<ushort>(500);
            const QDBusMessage reply = bus.call(msg, QDBus::Block, 2000);
            return reply.type() != QDBusMessage::ErrorMessage;
        };
        appliedAny = sendWall(tinexus::common::dbus::qservice::Wallpaper(),
                              tinexus::common::dbus::qpath::Wallpaper(),
                              tinexus::common::dbus::qinterface::Wallpaper()) || appliedAny;
        appliedAny = sendWall(tinexus::common::dbus::qservice::legacy::Wallpaper(),
                              tinexus::common::dbus::qpath::legacy::Wallpaper(),
                              tinexus::common::dbus::qinterface::legacy::Wallpaper()) || appliedAny;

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

    if (!appliedAny && bus.isConnected()) {
        setStatus(QStringLiteral("Saved wallpaper, but wallpaper service did not respond"), true);
        return false;
    }
    setStatus(QStringLiteral("Wallpaper applied"), false);
    return true;
}

bool PhotosBridge::moveCurrentToTrash() {
    if (m_currentPath.isEmpty() || !QFileInfo::exists(m_currentPath)) {
        setStatus(QStringLiteral("No image to trash"), true);
        return false;
    }
    const QString oldPath = m_currentPath;
    const QString oldName = QFileInfo(oldPath).fileName();
    std::filesystem::path trashed;
    const bool ok = tinexus::files::TrashManager::instance().move_to_trash(
        std::filesystem::path(oldPath.toStdString()), &trashed);
    if (!ok) {
        setStatus(QStringLiteral("Failed to move %1 to Trash").arg(oldName), true);
        return false;
    }
    const int prevIdx = m_currentIndex;
    m_folderImages.removeAll(oldPath);
    if (m_folderImages.isEmpty()) {
        m_currentPath.clear();
        m_currentIndex = -1;
        m_imageWidth = 0;
        m_imageHeight = 0;
        m_fileSizeStr.clear();
        m_formatStr.clear();
        m_imageValid = false;
        m_imageError.clear();
        m_isAnimated = false;
        m_rotationAngle = 0;
    } else {
        m_currentIndex = std::clamp(prevIdx, 0, static_cast<int>(m_folderImages.size()) - 1);
        m_currentPath = m_folderImages.at(m_currentIndex);
        ++m_imageRevision;
        m_rotationAngle = 0;
        readImageMetadata(m_currentPath);
    }
    setStatus(QStringLiteral("Moved %1 to Trash").arg(oldName), false);
    emit transformChanged();
    emit imageChanged();
    return true;
}

bool PhotosBridge::copyImageToClipboard() {
    if (m_currentPath.isEmpty() || !m_imageValid) {
        setStatus(QStringLiteral("No valid image to copy"), true);
        return false;
    }
    auto* cb = QGuiApplication::clipboard();
    if (!cb) return false;
    QImageReader reader(m_currentPath);
    reader.setAutoTransform(true);
    QImageReader::setAllocationLimit(160);
    QImage img = reader.read();
    if (img.isNull()) {
        setStatus(QStringLiteral("Could not decode image for clipboard"), true);
        return false;
    }
    const int rot = ((m_rotationAngle % 360) + 360) % 360;
    if (rot != 0) {
        QTransform tf;
        tf.rotate(rot);
        img = img.transformed(tf, Qt::SmoothTransformation);
    }
    cb->setImage(img);
    setStatus(QStringLiteral("Image copied to clipboard"), false);
    return true;
}

QString PhotosBridge::activeStartDir() const {
    if (!m_currentPath.isEmpty()) {
        const QString dir = QFileInfo(m_currentPath).absolutePath();
        if (QDir(dir).exists()) return dir;
    }
    QString pics = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return pics.isEmpty() ? QDir::homePath() : pics;
}

bool PhotosBridge::openFileWithFallback() {
    openFileDialog();
    return true;
}

QString PhotosBridge::appVersion() const {
    QFile f(QStringLiteral("/etc/tinexus/release"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("VERSION="))) {
                QString val = line.mid(8).trimmed();
                if (val.size() >= 2 && val.startsWith(QLatin1Char('"')) && val.endsWith(QLatin1Char('"'))) {
                    val = val.mid(1, val.size() - 2);
                }
                if (!val.isEmpty()) return val;
            }
        }
    }
    const QString v = QCoreApplication::applicationVersion();
    return v.isEmpty() ? QStringLiteral("0.1.0") : v;
}

QVariantList PhotosBridge::whatsNewEntries() const {
    QStringList candidates;
    if (qEnvironmentVariableIsSet("TINEXUS_PHOTOS_WHATS_NEW")) {
        candidates.append(qEnvironmentVariable("TINEXUS_PHOTOS_WHATS_NEW"));
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates.append(appDir + QStringLiteral("/../share/tinexus/photos/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus/photos/whats-new.json"));
    candidates.append(QStringLiteral("/usr/share/tinexus-photos/whats-new.json"));
#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
    candidates.append(appDir + QStringLiteral("/../src/photos/data/whats-new.json"));
    candidates.append(appDir + QStringLiteral("/../../src/photos/data/whats-new.json"));
    candidates.append(QStringLiteral("src/photos/data/whats-new.json"));
#endif
    for (const QString& path : std::as_const(candidates)) {
        if (path.isEmpty() || !QFileInfo::exists(path)) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isArray()) continue;
        QVariantList out;
        for (const QJsonValue& val : doc.array()) {
            if (val.isObject()) out.append(val.toObject().toVariantMap());
        }
        return out;
    }
    return {};
}

} // namespace tinexus::photos

#include "moc_PhotosBridge.cpp"
