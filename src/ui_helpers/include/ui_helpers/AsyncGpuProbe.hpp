// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// ============================================================================
// AsyncGpuProbe.hpp - Shared non-blocking GPU info resolver for Qt6 UI apps
// ============================================================================
// Reads compositor/user GPU cache via GpuInfoCache.hpp. On cache miss,
// corruption, or staleness, spawns `tinexus-hardware-probe --print-gpus` as a
// short-lived async QProcess with a timeout so Mesa/Vulkan/LLVM driver pages
// never load into UI processes and the UI thread never blocks.
// ============================================================================

#include <common/DisplayUtils.hpp>
#include <common/GpuInfoCache.hpp>

#include <QtCore/QCoreApplication>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <string>

namespace tinexus::common::ui {

class AsyncGpuProbe : public QObject {
public:
    struct Config {
        std::string cachePath;
        std::string runtimeGpuPath;
        std::string legacyGpuPath{"/run/tinexus/gpu"};
        std::string baseDrm{"/sys/class/drm"};
        std::string bootIdPath{"/proc/sys/kernel/random/boot_id"};
        std::string rendererKey;
        std::string helperBinaryOverride;
        bool useBinaryOverride{false};
        int timeoutMs{5000};
    };

    static Config defaultConfig() {
        Config cfg;
        cfg.cachePath = hardware::default_gpu_cache_path();
        cfg.runtimeGpuPath = hardware::default_runtime_gpu_path();
        cfg.legacyGpuPath = "/run/tinexus/gpu";
        cfg.baseDrm = "/sys/class/drm";
        cfg.bootIdPath = "/proc/sys/kernel/random/boot_id";
        cfg.rendererKey = hardware::DisplayUtils::get_renderer_backend_string();
        if (const char* envTimeout = std::getenv("TINEXUS_GPU_PROBE_TIMEOUT_MS")) {
            const int parsed = std::atoi(envTimeout);
            if (parsed > 0) {
                cfg.timeoutMs = std::clamp(parsed, 100, 30000);
            }
        }
        return cfg;
    }

    explicit AsyncGpuProbe(QObject* parent = nullptr)
        : QObject(parent) {}

    ~AsyncGpuProbe() override {
        cancel();
    }

    void cancel() {
        m_generation += 1;
        if (m_timer) {
            m_timer->stop();
            m_timer->deleteLater();
            m_timer.clear();
        }
        if (m_proc) {
            QProcess* p = m_proc;
            m_proc.clear();
            p->disconnect(this);
            if (p->state() != QProcess::NotRunning) {
                p->kill();
                p->waitForFinished(300);
            }
            p->deleteLater();
        }
    }

    bool isRunning() const {
        return m_proc && m_proc->state() != QProcess::NotRunning;
    }

    // Returns fresh cached GPU string immediately if available, else empty string.
    static QString tryReadFreshCache(const Config& cfg = defaultConfig()) {
        const std::string cached = hardware::read_fresh_cached_gpu(
            cfg.cachePath, cfg.runtimeGpuPath, cfg.baseDrm, cfg.bootIdPath, cfg.rendererKey);
        return cached.empty() ? QString() : QString::fromStdString(cached);
    }

    // Returns true if an async helper process was started; if the helper is missing,
    // invokes onResolved synchronously with the best fallback ("Unknown" if none) and returns false.
    bool startAsync(const Config& cfg, std::function<void(const QString&)> onResolved) {
        if (isRunning()) {
            return true;
        }

        const QString appDir = QCoreApplication::instance()
            ? QCoreApplication::applicationDirPath()
            : QString();
        const std::string helperPath = cfg.useBinaryOverride
            ? cfg.helperBinaryOverride
            : hardware::find_hardware_probe_binary(appDir.toStdString());

        const auto fallbackOrUnknown = [&cfg]() -> QString {
            const std::string fb = hardware::read_fallback_gpu_label(cfg.runtimeGpuPath, cfg.legacyGpuPath);
            return fb.empty() ? QStringLiteral("Unknown") : QString::fromStdString(fb);
        };

        if (helperPath.empty()) {
            if (onResolved) onResolved(fallbackOrUnknown());
            return false;
        }

        const quint64 gen = ++m_generation;
        auto* proc = new QProcess(this);
        auto* timer = new QTimer(this);
        timer->setSingleShot(true);
        m_proc = proc;
        m_timer = timer;

        auto finish = [this, gen, cfg, proc, timer, onResolved, fallbackOrUnknown](bool timedOut, int exitCode, QProcess::ExitStatus exitStatus) mutable {
            if (gen != m_generation) return;
            m_generation += 1;

            if (timer) {
                timer->stop();
                timer->deleteLater();
            }
            m_timer.clear();
            m_proc.clear();

            QString resolved;
            if (!timedOut && exitStatus == QProcess::NormalExit && exitCode == 0) {
                const QByteArray rawOut = proc->readAllStandardOutput();
                const std::string extracted = hardware::extract_gpu_label_from_output(
                    std::string_view(rawOut.constData(), static_cast<size_t>(rawOut.size())));
                if (hardware::is_valid_gpu_label(extracted)) {
                    hardware::GpuCacheEntry entry;
                    entry.gpus = extracted;
                    entry.drm_count = hardware::count_drm_gpu_cards(cfg.baseDrm);
                    entry.boot_id = hardware::read_boot_id(cfg.bootIdPath);
                    entry.renderer = cfg.rendererKey;
                    hardware::write_gpu_cache_file(cfg.cachePath, entry);
                    resolved = QString::fromStdString(extracted);
                }
            }

            if (proc->state() != QProcess::NotRunning) {
                proc->kill();
                proc->waitForFinished(300);
            }
            proc->deleteLater();

            if (resolved.isEmpty()) {
                resolved = fallbackOrUnknown();
            }
            if (onResolved) {
                onResolved(resolved);
            }
        };

        QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                         this, [finish](int exitCode, QProcess::ExitStatus exitStatus) mutable {
                             finish(false, exitCode, exitStatus);
                         });
        QObject::connect(proc, &QProcess::errorOccurred,
                         this, [finish](QProcess::ProcessError err) mutable {
                             if (err == QProcess::FailedToStart) {
                                 finish(false, -1, QProcess::CrashExit);
                             }
                         });
        QObject::connect(timer, &QTimer::timeout,
                         this, [finish]() mutable {
                             finish(true, -1, QProcess::CrashExit);
                         });

        proc->setProcessChannelMode(QProcess::SeparateChannels);
        proc->start(QString::fromStdString(helperPath), {QStringLiteral("--print-gpus")});
        timer->start(std::clamp(cfg.timeoutMs, 100, 30000));
        return true;
    }

private:
    QPointer<QProcess> m_proc;
    QPointer<QTimer> m_timer;
    quint64 m_generation{0};
};

} // namespace tinexus::common::ui
