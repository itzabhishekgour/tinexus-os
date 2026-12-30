// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// ============================================================================
// TinexusAppIconProvider.hpp — High-DPI App Icon Provider for Qt6 Shell Apps
// ============================================================================
// Qt6 UI-only header (never include in pure C++20 non-UI daemons).
// Resolves full-color Freedesktop app icons across Papirus, Adwaita, hicolor,
// pixmaps, and direct paths, rendering SVGs via QSvgRenderer (no dependency on
// optional qsvg imageformat plugins) and falling back through QIcon themes.
// ============================================================================

#include <common/DesktopEntryFilter.hpp>
#include <QtCore/QCache>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QColor>
#include <QtGui/QIcon>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtQuick/QQuickImageProvider>
#include <QtSvg/QSvgRenderer>
#include <algorithm>
#include <mutex>

namespace tinexus::common::ui {

class AppIconProvider : public QQuickImageProvider {
public:
    AppIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
        m_cache.setMaxCost(kMaxCacheBytes);
        if (QIcon::themeName().isEmpty() || QIcon::themeName() == QStringLiteral("hicolor")) {
            QIcon::setThemeName(QStringLiteral("Papirus"));
        }
        QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));

        m_searchDirs = {
            QStringLiteral("/usr/share/tinexus/icons"),
            QDir::currentPath() + QStringLiteral("/assets/icons"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/icons"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/icons"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/icons"),
            QStringLiteral("/usr/share/icons/Papirus/128x128/apps"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/apps"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/apps"),
            QStringLiteral("/usr/share/icons/Papirus/32x32/apps"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/places"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/places"),
            QStringLiteral("/usr/share/icons/Papirus/32x32/places"),
            QStringLiteral("/usr/share/icons/Papirus/24x24/places"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/32x32/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/24x24/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/scalable/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/categories"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/categories"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/devices"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/devices"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/actions"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/actions"),
            QStringLiteral("/usr/share/icons/Papirus/24x24/actions"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/status"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/status"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/64x64/apps"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/48x48/apps"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/64x64/places"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/64x64/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/48x48/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/32x32/mimetypes"),
            QStringLiteral("/usr/share/icons/hicolor/512x512/apps"),
            QStringLiteral("/usr/share/icons/hicolor/256x256/apps"),
            QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
            QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
            QStringLiteral("/usr/share/icons/hicolor/48x48/apps"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
            QStringLiteral("/usr/share/icons/hicolor/32x32/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/scalable/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/256x256/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/128x128/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/64x64/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/48x48/apps"),
            QStringLiteral("/usr/share/icons/Adwaita/scalable/apps"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/apps"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/devices"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/places"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/legacy"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/categories"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/status"),
            QStringLiteral("/usr/share/pixmaps"),
            QStringLiteral("/usr/share/tinexus"),
            QStringLiteral("/usr/share/tinexus/icons"),
            QStringLiteral("/usr/share/tinexus/logo"),
            QDir::currentPath() + QStringLiteral("/assets/logo"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/logo"),
        };

        m_statusDirs = {
            QStringLiteral("/usr/share/tinexus/icons/status"),
            QDir::currentPath() + QStringLiteral("/assets/icons/status"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/icons/status"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/icons/status"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/icons/status"),
        };

        const QString dataHome = userDataHome();
        if (!dataHome.isEmpty()) {
            const QStringList userIconDirs = {
                dataHome + QStringLiteral("/icons/hicolor/scalable/apps"),
                dataHome + QStringLiteral("/icons/hicolor/256x256/apps"),
                dataHome + QStringLiteral("/icons/hicolor/128x128/apps"),
                dataHome + QStringLiteral("/icons/hicolor/64x64/apps"),
                dataHome + QStringLiteral("/icons/hicolor/48x48/apps"),
                dataHome + QStringLiteral("/icons"),
                dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/scalable/apps"),
                dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/256x256/apps"),
                dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/128x128/apps"),
                dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/64x64/apps"),
            };
            for (qsizetype i = userIconDirs.size() - 1; i >= 0; --i) {
                m_searchDirs.prepend(userIconDirs.at(i));
            }
        }
    }

    ~AppIconProvider() override = default;

    void clearCache() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cache.clear();
    }

    static void reloadSystemIconThemes() {
        const QString cur = QIcon::themeName();
        const QString target = (cur.isEmpty() || cur == QStringLiteral("hicolor"))
                                   ? QStringLiteral("Papirus")
                                   : cur;
        QIcon::setThemeName(QStringLiteral("__tinexus_reload__"));
        QIcon::setThemeName(target);
    }

    static QString userDataHome() {
        const QByteArray xdg = qgetenv("XDG_DATA_HOME");
        if (!xdg.isEmpty()) {
            const QString p = QString::fromLocal8Bit(xdg);
            if (QDir::isAbsolutePath(p)) {
                return QDir::cleanPath(p);
            }
        }
        const QString home = QDir::homePath();
        return home.isEmpty() ? QString() : QDir::cleanPath(home + QStringLiteral("/.local/share"));
    }

    static void populateDesktopAndIconWatcher(QFileSystemWatcher& watcher) {
        QStringList dirs = {
            QStringLiteral("/usr/share/icons/hicolor"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
            QStringLiteral("/usr/share/icons/hicolor/256x256/apps"),
            QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
            QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
            QStringLiteral("/usr/share/icons/hicolor/48x48/apps"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/apps"),
            QStringLiteral("/usr/share/pixmaps"),
        };
        for (const auto& p : tinexus::common::desktop::standard_desktop_dirs()) {
            dirs << QString::fromStdString(p.string());
        }
        const QString dataHome = userDataHome();
        if (!dataHome.isEmpty()) {
            QDir().mkpath(dataHome + QStringLiteral("/applications"));
            dirs << (dataHome + QStringLiteral("/applications"))
                 << (dataHome + QStringLiteral("/flatpak/exports/share/applications"))
                 << dataHome
                 << (dataHome + QStringLiteral("/icons"))
                 << (dataHome + QStringLiteral("/icons/hicolor"))
                 << (dataHome + QStringLiteral("/icons/hicolor/scalable/apps"))
                 << (dataHome + QStringLiteral("/icons/hicolor/256x256/apps"))
                 << (dataHome + QStringLiteral("/icons/hicolor/128x128/apps"))
                 << (dataHome + QStringLiteral("/icons/hicolor/64x64/apps"))
                 << (dataHome + QStringLiteral("/icons/hicolor/48x48/apps"))
                 << (dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/scalable/apps"))
                 << (dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/256x256/apps"))
                 << (dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/128x128/apps"))
                 << (dataHome + QStringLiteral("/flatpak/exports/share/icons/hicolor/64x64/apps"));
        }
        const QStringList currentlyWatched = watcher.directories();
        QStringList added;
        auto watchOrNearestParent = [&](const QString& rawPath) {
            QString cur = QDir::cleanPath(rawPath);
            for (int depth = 0; depth < 5 && !cur.isEmpty() && cur != QLatin1String("/"); ++depth) {
                if (QFileInfo(cur).isDir()) {
                    if (!currentlyWatched.contains(cur) && !added.contains(cur)) {
                        watcher.addPath(cur);
                        added.append(cur);
                    }
                    return;
                }
                const QString parent = QFileInfo(cur).absolutePath();
                if (parent == cur) return;
                cur = parent;
            }
        };
        for (const auto& dir : dirs) {
            watchOrNearestParent(dir);
        }
    }

    static bool canResolveIcon(const QString& iconName) {
        QString clean = iconName.trimmed();
        const qsizetype qIdx = clean.indexOf(QLatin1Char('?'));
        if (qIdx >= 0) clean = clean.left(qIdx);
        if (clean.isEmpty()) return false;
        static AppIconProvider s_probe;
        if (!s_probe.findIconFile(clean).isEmpty()) return true;
        // Avoid mutating global QIcon::setThemeName() (thread-unsafe global state).
        if (!QIcon::fromTheme(clean).isNull()) return true;
        if (!clean.endsWith(QStringLiteral("-symbolic")) &&
            !QIcon::fromTheme(clean + QStringLiteral("-symbolic")).isNull()) {
            return true;
        }
        return !findSystemThemeIconFile(clean).isEmpty();
    }

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override {
        QString cleanName = id.trimmed();
        QString queryPart;
        QString colorParam;
        const qsizetype queryIdx = cleanName.indexOf(QLatin1Char('?'));
        if (queryIdx >= 0) {
            queryPart = cleanName.mid(queryIdx + 1);
            cleanName = cleanName.left(queryIdx).trimmed();
            QUrlQuery query(queryPart);
            colorParam = query.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded);
        }
        const QSize targetSize = (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
                                     ? requestedSize
                                     : QSize(64, 64);
        if (cleanName.isEmpty()) return {};

        const QString cacheKey = cleanName + QLatin1Char('@') +
                                 QString::number(targetSize.width()) + QLatin1Char('x') +
                                 QString::number(targetSize.height()) +
                                 (queryPart.isEmpty() ? QString() : (QLatin1Char('?') + queryPart));
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (const QPixmap* cached = m_cache.object(cacheKey)) {
                if (size && !cached->isNull()) *size = cached->size();
                return *cached;
            }
        }

        QPixmap pixmap;
        const QString filePath = findIconFile(cleanName);
        if (!filePath.isEmpty()) {
            pixmap = loadIconFromFile(filePath, targetSize);
        }

        if (pixmap.isNull()) {
            pixmap = loadViaQIconThemes(cleanName, targetSize);
        }

        // Fall back to generic application-x-executable icon when an absolute path or icon name is missing
        // (do not cache fallback so newly installed icons appear immediately on reload).
        bool usedFallback = false;
        if (pixmap.isNull() && colorParam.isEmpty() && cleanName != QStringLiteral("application-x-executable")) {
            usedFallback = true;
            const QString genFile = findIconFile(QStringLiteral("application-x-executable"));
            if (!genFile.isEmpty()) {
                pixmap = loadIconFromFile(genFile, targetSize);
            }
            if (pixmap.isNull()) {
                pixmap = loadViaQIconThemes(QStringLiteral("application-x-executable"), targetSize);
            }
        }

        if (!colorParam.isEmpty() && !pixmap.isNull()) {
            QColor tint(colorParam);
            if (tint.isValid()) {
                QPixmap tinted(pixmap.size());
                tinted.fill(Qt::transparent);
                QPainter painter(&tinted);
                painter.setCompositionMode(QPainter::CompositionMode_Source);
                painter.drawPixmap(0, 0, pixmap);
                painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
                painter.fillRect(tinted.rect(), tint);
                painter.end();
                pixmap = tinted;
            }
        }

        if (size && !pixmap.isNull()) {
            *size = pixmap.size();
        }

        if (!usedFallback && !pixmap.isNull()) {
            const qint64 rawBytes = static_cast<qint64>(pixmap.width()) * pixmap.height() * std::max(1, pixmap.depth() / 8);
            const int costBytes = static_cast<int>(std::clamp<qint64>(rawBytes, 1, kMaxCacheBytes));
            std::lock_guard<std::mutex> lock(m_mutex);
            m_cache.insert(cacheKey, new QPixmap(pixmap), costBytes);
        }
        return pixmap;
    }

private:
    QString findIconFile(const QString& name) const {
        if (name.startsWith(QLatin1Char('/')) && QFileInfo::exists(name)) {
            return name;
        }

        const bool isSymbolic = name.endsWith(QStringLiteral("-symbolic"));
        QStringList symCandidates;
        if (isSymbolic) {
            const QString base = name.left(name.length() - 9);
            symCandidates << name + QStringLiteral(".svg")
                          << base + QStringLiteral(".svg")
                          << name + QStringLiteral(".png")
                          << base + QStringLiteral(".png")
                          << name
                          << base;
            for (const auto& dir : m_statusDirs) {
                for (const auto& cand : symCandidates) {
                    const QString full = dir + QLatin1Char('/') + cand;
                    if (QFileInfo::exists(full)) {
                        return full;
                    }
                }
            }
        }

        QStringList candidates{
            name + QStringLiteral(".svg"),
            name + QStringLiteral(".png"),
            name,
            name + QStringLiteral("-symbolic.svg")
        };

        for (const auto& dir : m_searchDirs) {
            for (const auto& cand : candidates) {
                const QString full = dir + QLatin1Char('/') + cand;
                if (QFileInfo::exists(full)) {
                    return full;
                }
            }
        }
        return {};
    }

    static QPixmap loadIconFromFile(const QString& filePath, const QSize& targetSize) {
        if (filePath.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
            QSvgRenderer renderer(filePath);
            if (!renderer.isValid()) return {};
            QPixmap pm(targetSize);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            renderer.render(&p);
            p.end();
            return pm;
        }

        QPixmap pm(filePath);
        if (!pm.isNull() && pm.size() != targetSize) {
            pm = pm.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return pm;
    }

    static QString findSystemThemeIconFile(const QString& name) {
        const QStringList bases = {
            QStringLiteral("/usr/share/icons/Papirus"),
            QStringLiteral("/usr/share/icons/Papirus-Dark"),
            QStringLiteral("/usr/share/icons/Adwaita"),
            QStringLiteral("/usr/share/icons/hicolor")
        };
        const QStringList subdirs = {
            QStringLiteral("scalable/apps"), QStringLiteral("scalable/actions"),
            QStringLiteral("scalable/devices"), QStringLiteral("scalable/status"),
            QStringLiteral("scalable/categories"), QStringLiteral("scalable/places"),
            QStringLiteral("64x64/apps"), QStringLiteral("48x48/apps"),
            QStringLiteral("32x32/apps"), QStringLiteral("24x24/apps"),
            QStringLiteral("16x16/apps"), QStringLiteral("128x128/apps"),
            QStringLiteral("256x256/apps"),
            QStringLiteral("symbolic/actions"), QStringLiteral("symbolic/status"),
            QStringLiteral("symbolic/devices"), QStringLiteral("symbolic/apps")
        };
        QStringList files{
            name + QStringLiteral(".svg"),
            name + QStringLiteral(".png")
        };
        if (!name.endsWith(QStringLiteral("-symbolic"))) {
            files << (name + QStringLiteral("-symbolic.svg"));
        }
        for (const auto& base : bases) {
            if (!QFileInfo(base).isDir()) continue;
            for (const auto& sub : subdirs) {
                const QString dirPath = base + QLatin1Char('/') + sub;
                for (const auto& f : files) {
                    const QString full = dirPath + QLatin1Char('/') + f;
                    if (QFileInfo::exists(full)) return full;
                }
            }
        }
        return {};
    }

    static QPixmap loadViaQIconThemes(const QString& name, const QSize& targetSize) {
        QIcon icon = QIcon::fromTheme(name);
        if (icon.isNull() && !name.endsWith(QStringLiteral("-symbolic"))) {
            icon = QIcon::fromTheme(name + QStringLiteral("-symbolic"));
        }
        if (!icon.isNull()) {
            QPixmap pm = icon.pixmap(targetSize);
            if (!pm.isNull()) return pm;
        }
        const QString found = findSystemThemeIconFile(name);
        if (!found.isEmpty()) {
            return loadIconFromFile(found, targetSize);
        }
        return {};
    }

    static constexpr int kMaxCacheBytes = 8 * 1024 * 1024;
    QStringList m_searchDirs;
    QStringList m_statusDirs;
    QCache<QString, QPixmap> m_cache;
    std::mutex m_mutex;
};

} // namespace tinexus::common::ui
