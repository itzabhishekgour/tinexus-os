// SPDX-License-Identifier: GPL-2.0-or-later
// ============================================================================
// TinexusIconProvider.hpp — High-Resolution SVG Icon Provider for QML
// Ref: 05_UI_UX_GUIDELINES.md §7 (Iconography & Materials)
// ============================================================================
#pragma once

#include <QtQuick/QQuickImageProvider>
#include <QtGui/QIcon>
#include <QtGui/QPixmap>
#include <QtGui/QPainter>
#include <QtGui/QColor>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtCore/QHash>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QCoreApplication>
#include <QtSvg/QSvgRenderer>
#include <common/logger.hpp>
#include <mutex>

namespace tinexus::shell {

class TinexusIconProvider : public QQuickImageProvider {
public:
    TinexusIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
        // Standard XDG and project asset search paths
        m_searchDirs = {
            QStringLiteral("/usr/share/tinexus/icons/status"),
            QStringLiteral("/usr/share/tinexus/icons"),
            QStringLiteral("/usr/share/icons/Papirus/24x24/panel"),
            QStringLiteral("/usr/share/icons/Papirus/22x22/panel"),
            QStringLiteral("/usr/share/icons/Papirus/16x16/panel"),
            QStringLiteral("/usr/share/icons/Papirus/symbolic/status"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/24x24/panel"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/16x16/panel"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/apps"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/apps"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/mimetypes"),
            QStringLiteral("/usr/share/icons/Papirus/64x64/categories"),
            QStringLiteral("/usr/share/icons/Papirus/48x48/categories"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/64x64/apps"),
            QStringLiteral("/usr/share/icons/Papirus-Dark/48x48/apps"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/status"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/devices"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/actions"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/ui"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/legacy"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/apps"),
            QStringLiteral("/usr/share/icons/Adwaita/symbolic/categories"),
            QStringLiteral("/usr/share/icons/hicolor/512x512/apps"),
            QStringLiteral("/usr/share/icons/hicolor/256x256/apps"),
            QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
            QStringLiteral("/usr/share/icons/hicolor/64x64/apps"),
            QStringLiteral("/usr/share/icons/hicolor/48x48/apps"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/status"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/devices"),
            QStringLiteral("/usr/share/icons/hicolor/scalable/actions"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/scalable/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/128x128/apps"),
            QStringLiteral("/var/lib/flatpak/exports/share/icons/hicolor/64x64/apps"),
            QStringLiteral("/usr/share/tinexus"),
            QStringLiteral("/usr/share/tinexus/logo"),
            QStringLiteral("/usr/share/pixmaps"),
            QDir::currentPath() + QStringLiteral("/assets/icons"),
            QDir::currentPath() + QStringLiteral("/assets/logo"),
            QDir::currentPath() + QStringLiteral("/assets"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/icons"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/icons"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/icons"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/logo"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../assets/logo"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../../../assets/logo"),
            QCoreApplication::applicationDirPath() + QStringLiteral("/../share/tinexus")
        };

        const QString home = QDir::homePath();
        if (!home.isEmpty()) {
            const QStringList userIconDirs = {
                home + QStringLiteral("/.local/share/icons/hicolor/scalable/apps"),
                home + QStringLiteral("/.local/share/icons/hicolor/256x256/apps"),
                home + QStringLiteral("/.local/share/icons/hicolor/128x128/apps"),
                home + QStringLiteral("/.local/share/icons/hicolor/64x64/apps"),
                home + QStringLiteral("/.local/share/icons/hicolor/48x48/apps"),
                home + QStringLiteral("/.local/share/icons"),
                home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/scalable/apps"),
                home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/128x128/apps"),
                home + QStringLiteral("/.local/share/flatpak/exports/share/icons/hicolor/64x64/apps"),
            };
            for (qsizetype i = userIconDirs.size() - 1; i >= 0; --i) {
                m_searchDirs.prepend(userIconDirs.at(i));
            }
        }
    }

    ~TinexusIconProvider() override = default;

    void clearCache() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cache.clear();
    }

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override {
        // Parse ID and query parameters (e.g. "audio-volume-high-symbolic?color=#38BDF8&rev=1")
        QString cleanName = id;
        QString colorParam;
        QString revParam;
        const qsizetype queryIdx = cleanName.indexOf(QLatin1Char('?'));
        if (queryIdx >= 0) {
            QString queryStr = cleanName.mid(queryIdx + 1);
            cleanName = cleanName.left(queryIdx);
            QUrlQuery query(queryStr);
            colorParam = query.queryItemValue(QStringLiteral("color"), QUrl::FullyDecoded);
            revParam = query.queryItemValue(QStringLiteral("rev"));
        }

        QSize targetSize = (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
                               ? requestedSize
                                : QSize(24, 24);

        if (size) {
            *size = targetSize;
        }

        // Cache lookup
        QString cacheKey = cleanName + QStringLiteral("@") +
                           QString::number(targetSize.width()) + QStringLiteral("x") +
                           QString::number(targetSize.height()) + QStringLiteral(":") + colorParam +
                           (revParam.isEmpty() ? QString() : (QStringLiteral("#r") + revParam));

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_cache.find(cacheKey);
            if (it != m_cache.end()) {
                return it.value();
            }
        }

        // 1. Direct file resolution via QSvgRenderer
        QString filePath = findIconFile(cleanName);
        QPixmap pixmap;

        if (!filePath.isEmpty()) {
            if (filePath.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
                QSvgRenderer renderer(filePath);
                if (renderer.isValid()) {
                    QPixmap pm(targetSize);
                    pm.fill(Qt::transparent);
                    QPainter p(&pm);
                    p.setRenderHint(QPainter::Antialiasing);
                    renderer.render(&p);
                    p.end();
                    pixmap = pm;
                }
            } else {
                pixmap.load(filePath);
                if (!pixmap.isNull() && pixmap.size() != targetSize) {
                    pixmap = pixmap.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
            }
        }

        // 2. Resolve via QIcon system theme
        if (pixmap.isNull()) {
            QIcon icon = QIcon::fromTheme(cleanName);
            if (icon.isNull()) {
                if (cleanName.endsWith(QStringLiteral("-symbolic"))) {
                    QString stripped = cleanName.left(cleanName.length() - 9);
                    icon = QIcon::fromTheme(stripped);
                } else {
                    icon = QIcon::fromTheme(cleanName + QStringLiteral("-symbolic"));
                }
            }
            if (!icon.isNull()) {
                pixmap = icon.pixmap(targetSize);
            }
        }

        // 3. If still null, fall back to generic application-x-executable icon (never cache
        //    fallback permanently so newly installed icons replace it on watcher refresh)
        bool usedFallback = false;
        if (pixmap.isNull()) {
            usedFallback = true;
            if (colorParam.isEmpty() && cleanName != QStringLiteral("application-x-executable")) {
                const QString genPath = findIconFile(QStringLiteral("application-x-executable"));
                if (!genPath.isEmpty()) {
                    if (genPath.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)) {
                        QSvgRenderer renderer(genPath);
                        if (renderer.isValid()) {
                            QPixmap pm(targetSize);
                            pm.fill(Qt::transparent);
                            QPainter p(&pm);
                            p.setRenderHint(QPainter::Antialiasing);
                            renderer.render(&p);
                            p.end();
                            pixmap = pm;
                        }
                    } else {
                        pixmap.load(genPath);
                        if (!pixmap.isNull() && pixmap.size() != targetSize) {
                            pixmap = pixmap.scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                        }
                    }
                }
                if (pixmap.isNull()) {
                    QIcon genIcon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
                    if (!genIcon.isNull()) {
                        pixmap = genIcon.pixmap(targetSize);
                    }
                }
            }
            if (pixmap.isNull()) {
                pixmap = createFallbackPixmap(cleanName, targetSize, !colorParam.isEmpty());
            }
        }

        // 4. Apply color modulation / tinting if requested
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

        // Store non-fallback icons in cache
        if (!usedFallback && !pixmap.isNull()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_cache.insert(cacheKey, pixmap);
        }

        return pixmap;
    }

private:
    QString findIconFile(const QString& name) const {
        if (name.startsWith(QLatin1Char('/')) && QFileInfo::exists(name)) {
            return name;
        }
        const bool isSymbolic = name.endsWith(QStringLiteral("-symbolic"));
        QStringList candidateNames;
        if (isSymbolic) {
            candidateNames << name + QStringLiteral(".svg")
                           << name + QStringLiteral(".png")
                           << name;
            QString base = name.left(name.length() - 9);
            candidateNames << base + QStringLiteral(".svg")
                           << base + QStringLiteral(".png")
                           << base;
        } else {
            candidateNames << name + QStringLiteral("-symbolic.svg")
                           << name + QStringLiteral(".svg")
                           << name + QStringLiteral(".png")
                           << name;
        }

        for (const auto& dirPath : m_searchDirs) {
            // Only search the monochrome status SVG directory for "-symbolic" icon requests
            // so colored desktop app icons (e.g. "preferences-system") still resolve to Papirus.
            if (!isSymbolic && dirPath == QStringLiteral("/usr/share/tinexus/icons/status")) {
                continue;
            }
            for (const auto& cand : candidateNames) {
                QString fullPath = dirPath + QLatin1Char('/') + cand;
                if (QFileInfo::exists(fullPath)) {
                    return fullPath;
                }
            }
        }
        return QString();
    }

    QPixmap createFallbackPixmap(const QString& name, const QSize& size, bool tintedSymbolic = false) const {
        QPixmap pm(size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);

        if (name.contains(QStringLiteral("network-wired"))) {
            const int w = size.width();
            const int h = size.height();
            p.setPen(QPen(QColor(244, 242, 237, 235), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            // Ethernet jack / RJ45-style outline + trunk line
            p.drawRoundedRect(QRectF(w * 0.22, h * 0.16, w * 0.56, h * 0.44), 2.0, 2.0);
            p.drawLine(QPointF(w * 0.38, h * 0.24), QPointF(w * 0.38, h * 0.38));
            p.drawLine(QPointF(w * 0.50, h * 0.24), QPointF(w * 0.50, h * 0.38));
            p.drawLine(QPointF(w * 0.62, h * 0.24), QPointF(w * 0.62, h * 0.38));
            p.drawLine(QPointF(w * 0.50, h * 0.60), QPointF(w * 0.50, h * 0.80));
            p.drawLine(QPointF(w * 0.24, h * 0.80), QPointF(w * 0.76, h * 0.80));
        } else if (name.contains(QStringLiteral("software-update")) || name.contains(QStringLiteral("system-update"))) {
            const int w = size.width();
            const int h = size.height();
            p.setPen(QPen(QColor(244, 242, 237, 235), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(w * 0.16, h * 0.16, w * 0.68, h * 0.68), 3.0, 3.0);
            p.drawLine(QPointF(w * 0.50, h * 0.32), QPointF(w * 0.50, h * 0.66));
            p.drawLine(QPointF(w * 0.35, h * 0.51), QPointF(w * 0.50, h * 0.66));
            p.drawLine(QPointF(w * 0.65, h * 0.51), QPointF(w * 0.50, h * 0.66));
        } else if (name.contains(QStringLiteral("pan-down")) || name.contains(QStringLiteral("arrow-down"))) {
            // Down chevron arrow
            p.setPen(QPen(QColor(244, 242, 237, 210), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            int midX = size.width() / 2;
            int midY = size.height() / 2;
            p.drawLine(midX - 3, midY - 2, midX, midY + 2);
            p.drawLine(midX, midY + 2, midX + 3, midY - 2);
        } else if (name.contains(QStringLiteral("grid"))) {
            // 2x2 or 3x3 dot grid
            p.setBrush(QColor(244, 242, 237, 225));
            p.setPen(Qt::NoPen);
            int step = size.width() / 3;
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    p.drawEllipse(3 + c * step, 3 + r * step, 2, 2);
                }
            }
        } else if (tintedSymbolic) {
            // Subtle neutral glyph (tinted downstream when ?color= is provided)
            p.setBrush(QColor(244, 242, 237, 200));
            p.setPen(Qt::NoPen);
            int radius = std::min(size.width(), size.height()) / 3;
            p.drawEllipse(size.width() / 2 - radius, size.height() / 2 - radius, radius * 2, radius * 2);
        } else {
            // Medium-contrast generic app icon readable on both light and dark surfaces
            const qreal w = size.width();
            const qreal h = size.height();
            const qreal s = std::min(w, h);
            const QRectF card(w * 0.14, h * 0.14, w * 0.72, h * 0.72);
            p.setBrush(QColor(100, 116, 139, 225));
            p.setPen(QPen(QColor(71, 85, 105, 220), std::max(1.0, s * 0.04)));
            p.drawRoundedRect(card, s * 0.18, s * 0.18);
            p.setPen(QPen(QColor(241, 245, 249, 240), std::max(1.4, s * 0.06), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            const qreal cx = w * 0.5, cy = h * 0.5, r = s * 0.17;
            p.drawRoundedRect(QRectF(cx - r, cy - r, r * 2, r * 2), r * 0.35, r * 0.35);
            p.setBrush(QColor(241, 245, 249, 240));
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(cx, cy), r * 0.32, r * 0.32);
        }
        p.end();
        return pm;
    }

    QStringList m_searchDirs;
    QHash<QString, QPixmap> m_cache;
    std::mutex m_mutex;
};

} // namespace tinexus::shell
