// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// MonitorIconProvider.hpp — Dedicated SVG Icon Provider for tinexus-monitor
// ============================================================================
// Resolves and renders ONLY the 29 monochrome SVGs from tinexus-monitor-icons
// with optional ?tint=#rrggbb recoloring from Theme.qml tokens and negative
// lookup caching (zero repeated filesystem probes).
// ============================================================================
#pragma once

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QColor>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtQuick/QQuickImageProvider>
#include <QtSvg/QSvgRenderer>
#include <algorithm>
#include <mutex>

namespace tinexus::monitor {

class MonitorIconProvider final : public QQuickImageProvider {
public:
    MonitorIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
        if (qEnvironmentVariableIsSet("TINEXUS_MONITOR_ICONS_DIR")) {
            const QString envDir = QDir::cleanPath(qEnvironmentVariable("TINEXUS_MONITOR_ICONS_DIR"));
            if (!envDir.isEmpty()) m_searchDirs.append(envDir);
        }

        m_searchDirs << QStringLiteral("/usr/share/tinexus/icons/tinexus-monitor-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../share/tinexus/icons/tinexus-monitor-icons");

#ifdef TINEXUS_MONITOR_ICONS_DIR
        m_searchDirs << QStringLiteral(TINEXUS_MONITOR_ICONS_DIR);
#endif
        m_searchDirs << QDir::currentPath() + QStringLiteral("/assets/icons/tinexus-monitor-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/icons/tinexus-monitor-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/icons/tinexus-monitor-icons")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/icons/tinexus-monitor-icons")
                     << QStringLiteral("/workspace/assets/icons/tinexus-monitor-icons");
    }

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override {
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
            if (m_missingCache.contains(rel)) return {};
            const auto it = m_cache.constFind(cacheKey);
            if (it != m_cache.constEnd()) {
                if (size) *size = it.value().size();
                return it.value();
            }
        }

        const QString svgPath = resolveSvgPath(rel);
        if (svgPath.isEmpty()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_missingCache.insert(rel);
            return {};
        }

        QSvgRenderer renderer(svgPath);
        if (!renderer.isValid()) return {};

        QPixmap pm(targetSize);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            renderer.render(&p);
        }

        if (!tintStr.isEmpty()) {
            const QColor tintColor(tintStr);
            if (tintColor.isValid()) {
                QPainter tp(&pm);
                tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tp.fillRect(pm.rect(), tintColor);
            }
        }

        if (size) *size = pm.size();

        std::lock_guard<std::mutex> lock(m_mutex);
        m_cache.insert(cacheKey, pm);
        return pm;
    }

private:
    QString resolveSvgPath(const QString& rel) const {
        QString file = rel;
        if (!file.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
            file += QStringLiteral(".svg");
        }
        for (const QString& dir : m_searchDirs) {
            const QString candidate = dir + QLatin1Char('/') + file;
            if (QFileInfo::exists(candidate)) {
                return candidate;
            }
        }
        return {};
    }

    QStringList m_searchDirs;
    QHash<QString, QPixmap> m_cache;
    QSet<QString> m_missingCache;
    std::mutex m_mutex;
};

} // namespace tinexus::monitor
