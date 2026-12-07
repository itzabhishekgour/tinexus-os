// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// ============================================================================
// WindowThumbnailProvider.hpp — Zero-Copy/Seqlock SHM QQuickImageProvider
// ============================================================================
// Serves live compositor-captured window thumbnails to AppGridOverview.qml
// and AltTabHudWindow.qml via "image://windowthumb/<windowId>?rev=<n>".
// ============================================================================

#include <common/WindowThumbShm.hpp>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtGui/QImage>
#include <QtQuick/QQuickImageProvider>
#include <cstring>
#include <mutex>
#include <vector>

namespace tinexus::shell {

class WindowThumbnailProvider : public QQuickImageProvider {
public:
    WindowThumbnailProvider()
        : QQuickImageProvider(QQuickImageProvider::Image) {}

    bool setShmName(const QString& shmName) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const std::string utf8 = shmName.toStdString();
        if (utf8.empty()) {
            return false;
        }
        if (m_reader.is_open() && m_shmName == utf8) {
            return false;
        }
        if (m_reader.open(utf8)) {
            m_shmName = utf8;
            return true;
        }
        m_shmName.clear();
        return false;
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override {
        QString cleanId = id;
        const qsizetype qPos = cleanId.indexOf(QLatin1Char('?'));
        if (qPos >= 0) {
            cleanId = cleanId.left(qPos);
        }
        bool ok = false;
        const uint64_t winId = cleanId.toULongLong(&ok);
        if (!ok || winId == 0) {
            return placeholderImage(size);
        }

        uint16_t w = 0;
        uint16_t h = 0;
        uint32_t rev = 0;
        std::vector<uint8_t> pixels;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_reader.is_open() || !m_reader.read_window(winId, w, h, rev, pixels)) {
                return placeholderImage(size);
            }
        }
        (void)rev;

        QImage img(static_cast<int>(w), static_cast<int>(h), QImage::Format_ARGB32_Premultiplied);
        const size_t rowBytes = static_cast<size_t>(w) * 4u;
        for (int y = 0; y < static_cast<int>(h); ++y) {
            std::memcpy(img.scanLine(y),
                        pixels.data() + static_cast<size_t>(y) * rowBytes,
                        rowBytes);
        }
        if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0 &&
            (requestedSize.width() != img.width() || requestedSize.height() != img.height())) {
            img = img.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        if (size) {
            *size = img.size();
        }
        return img;
    }

private:
    static QImage placeholderImage(QSize* size) {
        QImage empty(1, 1, QImage::Format_ARGB32_Premultiplied);
        empty.fill(Qt::transparent);
        if (size) {
            *size = empty.size();
        }
        return empty;
    }

    std::mutex m_mutex;
    std::string m_shmName;
    tinexus::common::shm::WindowThumbShmReader m_reader;
};

} // namespace tinexus::shell
