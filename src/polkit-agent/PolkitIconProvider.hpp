// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// PolkitIconProvider.hpp — Status SVG + Verified System App Icon Providers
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
#include <QtGui/QIcon>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtQuick/QQuickImageProvider>
#include <QtSvg/QSvgRenderer>
#include <mutex>

namespace tinexus::polkit {

class PolkitIconProvider final : public QQuickImageProvider {
public:
    PolkitIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
        m_searchDirs << QStringLiteral("/usr/share/tinexus/icons/status")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../share/tinexus/icons/status");
#ifdef TINEXUS_STATUS_ICONS_DIR
        m_searchDirs << QStringLiteral(TINEXUS_STATUS_ICONS_DIR);
#endif
        m_searchDirs << QDir::currentPath() + QStringLiteral("/assets/icons/status")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/icons/status")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/icons/status")
                     << QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/icons/status");
    }

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override {
        const qsizetype qPos = id.indexOf(QLatin1Char('?'));
        QString name = (qPos >= 0) ? id.left(qPos) : id;
        while (name.startsWith(QLatin1Char('/'))) name.remove(0, 1);
        if (name.endsWith(QStringLiteral("-symbolic"))) {
            name.chop(9);
        }
        if (name.endsWith(QStringLiteral(".svg"))) {
            name.chop(4);
        }
        if (name.isEmpty() || name.contains(QStringLiteral(".."))) return {};

        QString tintStr;
        if (qPos >= 0) {
            const QUrlQuery query(id.mid(qPos + 1));
            tintStr = query.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded);
        }

        const QSize targetSize = (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
                                     ? requestedSize
                                     : QSize(24, 24);
        if (size) {
            *size = targetSize;
        }

        const QString cacheKey = name + QLatin1Char('@')
                               + QString::number(targetSize.width()) + QLatin1Char('x') + QString::number(targetSize.height())
                               + QLatin1Char(':') + tintStr;

        {
            std::lock_guard<std::mutex> lk(m_mutex);
            if (auto it = m_cache.find(cacheKey); it != m_cache.end()) {
                return it.value();
            }
            if (m_missing.contains(name)) {
                return {};
            }
        }

        QString svgPath;
        for (const QString& dir : m_searchDirs) {
            const QString cand = dir + QLatin1Char('/') + name + QStringLiteral(".svg");
            if (QFileInfo::exists(cand)) {
                svgPath = cand;
                break;
            }
        }
        if (svgPath.isEmpty()) {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_missing.insert(name);
            return {};
        }

        QSvgRenderer renderer(svgPath);
        if (!renderer.isValid()) {
            return {};
        }

        QPixmap pm(targetSize);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter);

        if (!tintStr.isEmpty()) {
            const QColor tint(tintStr);
            if (tint.isValid()) {
                painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
                painter.fillRect(pm.rect(), tint);
            }
        }
        painter.end();

        std::lock_guard<std::mutex> lk(m_mutex);
        m_cache.insert(cacheKey, pm);
        return pm;
    }

private:
    QStringList m_searchDirs;
    QHash<QString, QPixmap> m_cache;
    QSet<QString> m_missing;
    std::mutex m_mutex;
};

// Loads icons for VERIFIED system apps only (never reads user home icon dirs directly).
class PolkitAppIconProvider final : public QQuickImageProvider {
public:
    PolkitAppIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override {
        const QString name = QUrl::fromPercentEncoding(id.toUtf8()).trimmed();
        if (name.isEmpty() || name.contains(QStringLiteral(".."))) return {};

        const QSize targetSize = (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
                                     ? requestedSize
                                     : QSize(32, 32);
        if (size) {
            *size = targetSize;
        }

        // Only allow absolute paths under /usr/share/ (never user-writable locations).
        if (name.startsWith(QLatin1Char('/'))) {
            if (!name.startsWith(QStringLiteral("/usr/share/"))) return {};
            QPixmap pm(name);
            if (pm.isNull()) return {};
            return pm.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }

        static const QStringList kSystemIconPaths = {
            QStringLiteral("/usr/share/pixmaps"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
            QStringLiteral("/usr/share/icons/hicolor/256x256/apps"),
            QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
            QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
            QStringLiteral("/usr/share/icons/hicolor/48x48/apps"),
            QStringLiteral("/usr/share/tinexus/icons"),
        };
        for (const QString& dir : kSystemIconPaths) {
            for (const char* ext : {".svg", ".png", ""}) {
                const QString cand = dir + QLatin1Char('/') + name + QLatin1String(ext);
                if (QFileInfo::exists(cand)) {
                    if (cand.endsWith(QStringLiteral(".svg"))) {
                        QSvgRenderer r(cand);
                        if (r.isValid()) {
                            QPixmap pm(targetSize);
                            pm.fill(Qt::transparent);
                            QPainter p(&pm);
                            p.setRenderHint(QPainter::Antialiasing);
                            r.render(&p);
                            p.end();
                            return pm;
                        }
                    } else {
                        QPixmap pm(cand);
                        if (!pm.isNull()) {
                            return pm.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                        }
                    }
                }
            }
        }

        static const QStringList kStatusIconPaths = {
            QStringLiteral("/usr/share/tinexus/icons/status"),
#ifdef TINEXUS_STATUS_ICONS_DIR
            QStringLiteral(TINEXUS_STATUS_ICONS_DIR),
#endif
        };
        for (const QString& dir : kStatusIconPaths) {
            const QString cand = dir + QLatin1Char('/') + name + QStringLiteral(".svg");
            if (QFileInfo::exists(cand)) {
                QSvgRenderer r(cand);
                if (r.isValid()) {
                    QPixmap pm(targetSize);
                    pm.fill(Qt::transparent);
                    QPainter p(&pm);
                    p.setRenderHint(QPainter::Antialiasing);
                    r.render(&p);
                    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    p.fillRect(pm.rect(), QColor(QStringLiteral("#FFFFFF")));
                    p.end();
                    return pm;
                }
            }
        }

        return {};
    }
};

} // namespace tinexus::polkit
