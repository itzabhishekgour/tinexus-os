// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// ============================================================================
// AsyncThumbnailProvider.hpp — Async Disk + Memory Cached Thumbnail Provider
// Supports Images (QImageReader), PDFs (pdftoppm), and Videos (ffmpegthumbnailer/ffmpeg)
// ============================================================================
#include <QtCore/QCache>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QProcess>
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThreadPool>
#include <QtCore/QUrl>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtQuick/QQuickAsyncImageProvider>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>

namespace tinexus::files {

class AsyncThumbnailCache {
public:
    static AsyncThumbnailCache& instance() {
        static AsyncThumbnailCache s_inst;
        return s_inst;
    }

    QString cacheDir() const {
        QString base = qEnvironmentVariable("XDG_CACHE_HOME");
        if (base.isEmpty()) {
            QString home = qEnvironmentVariable("HOME");
            if (home.isEmpty()) home = QDir::homePath();
            base = home + QStringLiteral("/.cache");
        }
        return base + QStringLiteral("/tinexus/thumbnails");
    }

    QString cacheKey(const QString& path, qint64 mtimeMs, const QSize& target) const {
        const QByteArray raw = (path + QLatin1Char('|') +
                                QString::number(mtimeMs) + QLatin1Char('|') +
                                QString::number(target.width()) + QLatin1Char('x') +
                                QString::number(target.height())).toUtf8();
        return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
    }

    bool lookupMemory(const QString& key, QImage& out) {
        std::lock_guard<std::mutex> lock(m_mu);
        if (const QImage* cached = m_memCache.object(key)) {
            out = *cached;
            return true;
        }
        return false;
    }

    void storeMemory(const QString& key, const QImage& img) {
        if (img.isNull()) return;
        std::lock_guard<std::mutex> lock(m_mu);
        m_memCache.insert(key, new QImage(img), 1);
    }

    void clear() {
        std::lock_guard<std::mutex> lock(m_mu);
        m_memCache.clear();
    }

private:
    AsyncThumbnailCache() { m_memCache.setMaxCost(256); }
    std::mutex m_mu;
    QCache<QString, QImage> m_memCache;
};

class AsyncThumbnailResponse final : public QQuickImageResponse {
public:
    AsyncThumbnailResponse(QString id, QSize requestedSize)
        : m_state(std::make_shared<SharedState>()) {
        m_state->id = std::move(id);
        m_state->requestedSize = requestedSize;
        m_state->owner = this;

        // Capture only the shared_ptr state (never raw `this`) so destructor
        // never races with QThreadPool execution (C-8).
        std::shared_ptr<SharedState> state = m_state;
        QThreadPool::globalInstance()->start([state]() {
            if (!state->cancelled.load(std::memory_order_acquire)) {
                QImage img = runWorker(state->id, state->requestedSize, state->cancelled);
                std::lock_guard<std::mutex> lock(state->mu);
                if (!state->alive || !state->owner) {
                    return;
                }
                state->image = std::move(img);
                // Hold state->mu across QueuedConnection post so owner cannot be
                // destroyed mid-invokeMethod; queued event runs safely later.
                QMetaObject::invokeMethod(state->owner, [state]() {
                    QQuickImageResponse* target = nullptr;
                    {
                        std::lock_guard<std::mutex> innerLock(state->mu);
                        if (state->alive) target = state->owner;
                    }
                    // Emit outside state->mu so connected slots calling textureFactory() never deadlock.
                    if (target) emit target->finished();
                }, Qt::QueuedConnection);
                return;
            }
            std::lock_guard<std::mutex> lock(state->mu);
            if (state->alive && state->owner) {
                QMetaObject::invokeMethod(state->owner, [state]() {
                    QQuickImageResponse* target = nullptr;
                    {
                        std::lock_guard<std::mutex> innerLock(state->mu);
                        if (state->alive) target = state->owner;
                    }
                    if (target) emit target->finished();
                }, Qt::QueuedConnection);
            }
        });
    }

    ~AsyncThumbnailResponse() override {
        std::lock_guard<std::mutex> lock(m_state->mu);
        m_state->cancelled.store(true, std::memory_order_release);
        m_state->alive = false;
        m_state->owner = nullptr;
    }

    QQuickTextureFactory* textureFactory() const override {
        std::lock_guard<std::mutex> lock(m_state->mu);
        if (m_state->image.isNull()) return nullptr;
        return QQuickTextureFactory::textureFactoryForImage(m_state->image);
    }

    void cancel() override {
        m_state->cancelled.store(true, std::memory_order_release);
    }

private:
    struct SharedState {
        std::mutex mu;
        QString id;
        QSize requestedSize;
        QImage image;
        std::atomic<bool> cancelled{false};
        bool alive{true};
        QQuickImageResponse* owner{nullptr};
    };

    static QImage runWorker(const QString& id,
                            const QSize& requestedSize,
                            const std::atomic<bool>& cancelled) {
        if (cancelled.load(std::memory_order_acquire)) return {};

        const QString filePath = QUrl::fromPercentEncoding(id.toUtf8());
        if (filePath.isEmpty()) return {};
        QFileInfo fi(filePath);
        if (!fi.exists() || fi.isDir() || !fi.isReadable()) return {};

        const QSize target = (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0)
                                 ? QSize(std::clamp(requestedSize.width(), 32, 256),
                                         std::clamp(requestedSize.height(), 32, 256))
                                 : QSize(128, 128);
        const qint64 mtimeMs = fi.lastModified().toMSecsSinceEpoch();
        auto& cache = AsyncThumbnailCache::instance();
        const QString key = cache.cacheKey(fi.absoluteFilePath(), mtimeMs, target);

        // 1. Fast RAM cache hit
        QImage memImg;
        if (cache.lookupMemory(key, memImg)) {
            return memImg;
        }

        // 2. Persistent disk cache hit ($XDG_CACHE_HOME/tinexus/thumbnails/<sha256>.png)
        const QString diskDir = cache.cacheDir();
        const QString diskFile = diskDir + QLatin1Char('/') + key + QStringLiteral(".png");
        if (QFileInfo::exists(diskFile)) {
            QImage diskImg(diskFile);
            if (!diskImg.isNull()) {
                cache.storeMemory(key, diskImg);
                return diskImg;
            }
        }

        if (cancelled.load(std::memory_order_acquire)) return {};

        const QString ext = fi.suffix().toLower();
        QImage generated;
        if (ext == QLatin1String("pdf")) {
            generated = renderPdfThumbnail(fi.absoluteFilePath(), target);
        } else if (ext == QLatin1String("mp4") || ext == QLatin1String("mkv") ||
                   ext == QLatin1String("mov") || ext == QLatin1String("avi") ||
                   ext == QLatin1String("webm") || ext == QLatin1String("flv")) {
            generated = renderVideoThumbnail(fi.absoluteFilePath(), target);
        } else {
            generated = renderImageThumbnail(fi.absoluteFilePath(), target);
        }

        if (generated.isNull() || cancelled.load(std::memory_order_acquire)) return {};

        QDir().mkpath(diskDir);
        // Atomic unique temp file via QSaveFile so concurrent threads never clobber .tmp.png
        QSaveFile sf(diskFile);
        if (sf.open(QIODevice::WriteOnly)) {
            if (generated.save(&sf, "PNG")) {
                sf.commit();
            } else {
                sf.cancelWriting();
            }
        }
        cache.storeMemory(key, generated);
        return generated;
    }

    static QImage renderImageThumbnail(const QString& path, const QSize& target) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && orig.width() > 0 && orig.height() > 0) {
            reader.setScaledSize(orig.scaled(target, Qt::KeepAspectRatio));
        } else {
            reader.setScaledSize(target);
        }
        return reader.read();
    }

    static QImage renderPdfThumbnail(const QString& path, const QSize& target) {
        if (!QFileInfo::exists(QStringLiteral("/usr/bin/pdftoppm"))) return {};
        QTemporaryDir tmp;
        if (!tmp.isValid()) return {};
        const QString prefix = tmp.path() + QStringLiteral("/page");
        const int dim = std::max(target.width(), target.height());
        QProcess proc;
        proc.start(QStringLiteral("/usr/bin/pdftoppm"), {
                       QStringLiteral("-png"),
                       QStringLiteral("-singlefile"),
                       QStringLiteral("-f"), QStringLiteral("1"),
                       QStringLiteral("-scale-to"), QString::number(dim),
                       path,
                       prefix
                   });
        if (!proc.waitForFinished(3000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
            return {};
        }
        const QString outPng = prefix + QStringLiteral(".png");
        if (!QFileInfo::exists(outPng)) return {};
        return renderImageThumbnail(outPng, target);
    }

    static QImage renderVideoThumbnail(const QString& path, const QSize& target) {
        QTemporaryDir tmp;
        if (!tmp.isValid()) return {};
        const QString outPng = tmp.path() + QStringLiteral("/frame.png");
        const int dim = std::max(target.width(), target.height());
        if (QFileInfo::exists(QStringLiteral("/usr/bin/ffmpegthumbnailer"))) {
            QProcess proc;
            proc.start(QStringLiteral("/usr/bin/ffmpegthumbnailer"), {
                           QStringLiteral("-i"), path,
                           QStringLiteral("-o"), outPng,
                           QStringLiteral("-s"), QString::number(dim)
                       });
            if (proc.waitForFinished(3000) && proc.exitStatus() == QProcess::NormalExit &&
                proc.exitCode() == 0 && QFileInfo::exists(outPng)) {
                return renderImageThumbnail(outPng, target);
            }
        }
        if (QFileInfo::exists(QStringLiteral("/usr/bin/ffmpeg"))) {
            QProcess proc;
            proc.start(QStringLiteral("/usr/bin/ffmpeg"), {
                           QStringLiteral("-y"),
                           QStringLiteral("-ss"), QStringLiteral("00:00:01"),
                           QStringLiteral("-i"), path,
                           QStringLiteral("-vframes"), QStringLiteral("1"),
                           QStringLiteral("-vf"), QStringLiteral("scale=%1:-1").arg(dim),
                           outPng
                       });
            if (proc.waitForFinished(3000) && proc.exitStatus() == QProcess::NormalExit &&
                proc.exitCode() == 0 && QFileInfo::exists(outPng)) {
                return renderImageThumbnail(outPng, target);
            }
        }
        return {};
    }

    std::shared_ptr<SharedState> m_state;
};

class FileThumbnailProvider final : public QQuickAsyncImageProvider {
public:
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override {
        return new AsyncThumbnailResponse(id, requestedSize);
    }
};

} // namespace tinexus::files
