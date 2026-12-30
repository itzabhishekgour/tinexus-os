// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// FileIconProvider.hpp — Dedicated SVG Icon Provider for tinexus-files
// ============================================================================
// Resolves and renders ONLY SVGs from tinexus-file-icons (no legacy theme or
// shape fallbacks). Supports high-DPI scaling and optional ?tint=#rrggbb for
// monochrome UI glyphs across Tinexus Daylight and Tinexus Dusk themes.
// ============================================================================
#pragma once

#include <QtCore/QCache>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtQuick/QQuickImageProvider>
#include <QtSvg/QSvgRenderer>
#include <algorithm>
#include <mutex>

namespace tinexus::files {

class FileIconProvider final : public QQuickImageProvider {
public:
    FileIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
        m_cache.setMaxCost(kMaxCacheBytes);
        if (qEnvironmentVariableIsSet("TINEXUS_FILE_ICONS_DIR")) {
            const QString envDir = QDir::cleanPath(qEnvironmentVariable("TINEXUS_FILE_ICONS_DIR"));
            if (!envDir.isEmpty()) m_searchDirs.append(envDir);
        }

        m_searchDirs << QStringLiteral("/usr/share/tinexus/icons/tinexus-file-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../share/tinexus/icons/tinexus-file-icons");

#if !defined(NDEBUG) || defined(TINEXUS_DEV_BUILD)
        m_searchDirs << QDir::currentPath() + QStringLiteral("/assets/icons/tinexus-file-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/icons/tinexus-file-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/icons/tinexus-file-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/icons/tinexus-file-icons")
                     << QStringLiteral("/workspace/assets/icons/tinexus-file-icons");
#endif
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override {
        const qsizetype qPos = id.indexOf(QLatin1Char('?'));
        QString rel = (qPos >= 0) ? id.left(qPos) : id;
        while (rel.startsWith(QLatin1Char('/'))) rel.remove(0, 1);
        if (rel.isEmpty() || rel.contains(QStringLiteral(".."))) return {};

        QString tintStr;
        if (qPos >= 0) {
            const QUrlQuery query(id.mid(qPos + 1));
            tintStr = query.queryItemValue(QStringLiteral("tint"), QUrl::FullyDecoded);
        }

        const int w = (requestedSize.isValid() && requestedSize.width() > 0)
                          ? std::clamp(requestedSize.width(), 8, 512)
                          : 32;
        const int h = (requestedSize.isValid() && requestedSize.height() > 0)
                          ? std::clamp(requestedSize.height(), 8, 512)
                          : w;
        const QSize targetSize(w, h);

        const QString cacheKey = QStringLiteral("%1@%2x%3#%4")
                                     .arg(rel)
                                     .arg(targetSize.width())
                                     .arg(targetSize.height())
                                     .arg(tintStr);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (const QImage* cached = m_cache.object(cacheKey)) {
                if (size) *size = cached->size();
                return *cached;
            }
        }

        const QString svgPath = resolveSvgPath(rel);
        if (svgPath.isEmpty()) return {};

        QSvgRenderer renderer(svgPath);
        if (!renderer.isValid()) return {};

        QImage img(targetSize, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        {
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            renderer.render(&p);
        }

        if (!tintStr.isEmpty()) {
            const QColor tintColor(tintStr);
            if (tintColor.isValid()) {
                QImage tinted(targetSize, QImage::Format_ARGB32_Premultiplied);
                tinted.fill(Qt::transparent);
                QPainter p(&tinted);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.setCompositionMode(QPainter::CompositionMode_Source);
                p.drawImage(0, 0, img);
                p.setCompositionMode(QPainter::CompositionMode_SourceIn);
                p.fillRect(tinted.rect(), tintColor);
                p.end();
                img = std::move(tinted);
            }
        }

        if (size) *size = img.size();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const int costBytes = static_cast<int>(std::clamp<qsizetype>(img.sizeInBytes(), 1, kMaxCacheBytes));
            m_cache.insert(cacheKey, new QImage(img), costBytes);
        }
        return img;
    }

private:
    QString resolveSvgPath(const QString& relName) const {
        const QString relSvg = relName.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)
                                   ? relName
                                   : (relName + QStringLiteral(".svg"));
        for (const QString& rootDir : m_searchDirs) {
            const QString candidate = rootDir + QLatin1Char('/') + relSvg;
            if (QFileInfo::exists(candidate)) {
                return candidate;
            }
        }
        return {};
    }

    static constexpr int kMaxCacheBytes = 8 * 1024 * 1024;
    QStringList m_searchDirs;
    QCache<QString, QImage> m_cache;
    std::mutex m_mutex;
};

} // namespace tinexus::files
