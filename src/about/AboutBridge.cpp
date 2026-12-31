// SPDX-License-Identifier: GPL-2.0-or-later
#include "AboutBridge.hpp"
#include "SystemProbe.hpp"
#include <common/AppearanceUtils.hpp>
#include <common/DBusNames.hpp>
#include <common/DisplayUtils.hpp>
#include <common/GpuInfoCache.hpp>
#include <common/MemoryInfo.hpp>
#include <common/PlatformServices.hpp>
#include <common/logger.hpp>
#include <common/version.hpp>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtCore/QUrl>
#include <QtDBus/QDBusConnection>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <sys/utsname.h>

namespace tinexus::about {

namespace {

std::string detect_windowing_system() {
    const char* sess = std::getenv("XDG_SESSION_TYPE");
    if (sess && *sess) {
        const std::string low = probe::to_lower_copy(probe::trim_copy(sess));
        if (low == "wayland") return "Wayland";
        if (low == "x11") return "X11";
        std::string cap = low;
        cap[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(cap[0])));
        return cap;
    }
    if (const char* wd = std::getenv("WAYLAND_DISPLAY"); wd && *wd) return "Wayland";
    if (const char* xd = std::getenv("DISPLAY"); xd && *xd) return "X11";
    return "Unknown";
}

std::string displays_toml_path() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) {
        return (std::filesystem::path(xdg) / "tinexus" / "displays.toml").string();
    }
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return (std::filesystem::path(home) / ".config" / "tinexus" / "displays.toml").string();
    }
    return {};
}

std::string read_first_cache_size(const std::string& level_want) {
    QDir dir(QStringLiteral("/sys/devices/system/cpu/cpu0/cache"));
    if (!dir.exists()) return {};
    const QStringList entries = dir.entryList({QStringLiteral("index*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : entries) {
        const std::string base = dir.filePath(entry).toStdString();
        const std::string lvl = probe::trim_copy(probe::read_text_file(base + "/level"));
        if (lvl == level_want) {
            return probe::trim_copy(probe::read_text_file(base + "/size"));
        }
    }
    return {};
}

struct ProbeSnapshot {
    bool has_static{false};
    QString os_title;
    QString base_system;
    QString release_version;
    QString release_codename;
    QString release_channel;
    QString release_summary;
    QString hostname;
    QString os_type;
    QString os_arch;
    QString kernel_version;
    QString windowing_system;
    QString compositor_info;
    QString hardware_model;
    QString virtualization;
    QString graphics_info;
    probe::CpuDetails cpu;
    QString display_name;
    QString display_resolution;
    QString display_refresh_rate;
    QString display_scale;
    QString display_renderer;
    QString display_summary;

    QString mem_info;
    QString mem_used_text;
    QString mem_total_text;
    int mem_used_pct{0};
    probe::StorageStats storage;
    QVariantList services;
    int active_services{0};
    int total_services{0};
};

ProbeSnapshot collect_snapshot(bool include_static) {
    ProbeSnapshot snap;
    snap.has_static = include_static;

    if (include_static) {
        const std::string pretty = hardware::DisplayUtils::get_os_pretty_name();
        snap.os_title = pretty.empty() ? QStringLiteral("Unknown") : QString::fromStdString(pretty);

        std::string base = probe::parse_lsb_release_description(
            probe::read_text_file("/etc/upstream-release/lsb-release"));
        if (base.empty()) {
            base = probe::parse_lsb_release_description(
                probe::read_text_file("/etc/lsb-release"));
        }
        snap.base_system = base.empty() ? QStringLiteral("Unknown") : QString::fromStdString(base);

        const std::string fallback_ver(tinexus::VERSION_STRING.data(), tinexus::VERSION_STRING.size());
        const auto rel = probe::parse_release_text(
            probe::read_text_file("/etc/tinexus/release"),
            probe::read_text_file("/etc/apt/sources.list.d/tinexus.sources"),
            fallback_ver);
        snap.release_version = rel.version.empty() ? QStringLiteral("Unknown") : QString::fromStdString(rel.version);
        snap.release_codename = QString::fromStdString(rel.codename);
        snap.release_channel = QString::fromStdString(rel.channel);
        snap.release_summary = QString::fromStdString(rel.formatted_summary());

        struct utsname un{};
        if (::uname(&un) == 0) {
            const std::string sysname = un.sysname;
            const std::string release = un.release;
            const std::string machine = un.machine;
            const std::string nodename = un.nodename;
            snap.hostname = nodename.empty() ? QStringLiteral("Unknown") : QString::fromStdString(nodename);
            snap.os_arch = machine.empty() ? QStringLiteral("Unknown") : QString::fromStdString(machine);
            snap.os_type = QString::fromStdString(probe::detect_os_type(machine));
            snap.kernel_version = (!sysname.empty() && !release.empty())
                ? QString::fromStdString(sysname + " " + release)
                : QStringLiteral("Unknown");
        } else {
            snap.hostname = QStringLiteral("Unknown");
            snap.os_arch = QStringLiteral("Unknown");
            snap.os_type = QStringLiteral("Unknown");
            snap.kernel_version = QStringLiteral("Unknown");
        }

        snap.windowing_system = QString::fromStdString(detect_windowing_system());
        const std::string comp = hardware::DisplayUtils::get_compositor_version_string();
        snap.compositor_info = comp.empty() ? QStringLiteral("Unknown") : QString::fromStdString(comp);
        snap.hardware_model = QString::fromStdString(probe::clean_hardware_model(
            probe::read_text_file("/sys/class/dmi/id/sys_vendor"),
            probe::read_text_file("/sys/class/dmi/id/product_name")));

        snap.cpu = probe::parse_cpuinfo_details(
            probe::read_text_file("/proc/cpuinfo"),
            probe::read_text_file("/sys/devices/system/cpu/cpu0/cpufreq/base_frequency"),
            probe::read_text_file("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq"),
            read_first_cache_size("2"),
            read_first_cache_size("3"));

        const auto disp = hardware::DisplayUtils::get_primary_display();
        const std::string conn = (disp.connector_name.empty() || disp.connector_name == "unknown")
            ? "Unknown"
            : disp.connector_name;
        snap.display_name = QString::fromStdString(conn);

        if (!disp.resolution.empty() && disp.resolution != "unknown") {
            std::string res_fmt = disp.resolution;
            const size_t x_pos = res_fmt.find('x');
            if (x_pos != std::string::npos) res_fmt.replace(x_pos, 1, " × ");
            snap.display_resolution = QString::fromStdString(res_fmt);
        } else {
            snap.display_resolution = QStringLiteral("Unknown");
        }

        if (!disp.refresh_rate.empty() && disp.refresh_rate != "unknown") {
            std::string hz = disp.refresh_rate;
            if (hz.find("Hz") == std::string::npos) hz += " Hz";
            snap.display_refresh_rate = QString::fromStdString(hz);
        } else {
            snap.display_refresh_rate = QStringLiteral("Unknown");
        }

        const std::string dpath = displays_toml_path();
        snap.display_scale = dpath.empty()
            ? QStringLiteral("Unknown")
            : QString::fromStdString(probe::parse_displays_toml_scale(probe::read_text_file(dpath), conn));

        const std::string rend = hardware::DisplayUtils::get_renderer_backend_string();
        snap.display_renderer = rend.empty() ? QStringLiteral("Unknown") : QString::fromStdString(rend);

        QStringList sum_parts;
        if (snap.display_resolution != QStringLiteral("Unknown")) {
            QString mode = snap.display_resolution;
            if (snap.display_refresh_rate != QStringLiteral("Unknown")) {
                mode += QStringLiteral(" @ ") + snap.display_refresh_rate;
            }
            sum_parts.append(mode);
        }
        if (snap.display_scale != QStringLiteral("Unknown")) {
            sum_parts.append(snap.display_scale);
        }
        snap.display_summary = sum_parts.isEmpty() ? QStringLiteral("Unknown") : sum_parts.join(QStringLiteral(" · "));
    }

    // Dynamic lightweight probes (safe to refresh without touching GPUs)
    const auto mem = tinexus::common::read_memory_info();
    if (mem.valid) {
        const int pct = std::clamp(static_cast<int>(std::llround(mem.used_percent())), 0, 100);
        snap.mem_used_pct = pct;
        snap.mem_used_text = QStringLiteral("%1 GiB").arg(QString::number(mem.used_gib(), 'f', 1));
        snap.mem_total_text = QStringLiteral("%1 GiB").arg(QString::number(mem.total_gib(), 'f', 1));
        snap.mem_info = QStringLiteral("%1 / %2 (%3% used)")
            .arg(snap.mem_used_text, snap.mem_total_text, QString::number(pct));
    } else {
        snap.mem_used_pct = 0;
        snap.mem_used_text = QStringLiteral("Unknown");
        snap.mem_total_text = QStringLiteral("Unknown");
        snap.mem_info = QStringLiteral("Unknown");
    }

    snap.storage = probe::read_root_storage();

    const auto svcs = tinexus::platform::PlatformServices::query_supervised_services();
    snap.total_services = static_cast<int>(svcs.size());
    QVariantList runningList;
    QVariantList standbyList;
    for (const auto& s : svcs) {
        if (s.active) ++snap.active_services;
        QVariantMap map;
        map[QStringLiteral("name")] = QString::fromStdString(s.name);
        map[QStringLiteral("role")] = QString::fromStdString(s.role);
        map[QStringLiteral("active")] = s.active;
        map[QStringLiteral("status")] = s.active ? QStringLiteral("Running") : QStringLiteral("Standby");
        map[QStringLiteral("pidText")] = s.active ? QString::number(s.pid) : QStringLiteral("-");
        if (s.active) {
            runningList.append(map);
        } else {
            standbyList.append(map);
        }
    }
    snap.services = runningList;
    snap.services.append(standbyList);

    return snap;
}

} // namespace

AboutBridge::AboutBridge(QObject* parent)
    : QObject(parent)
    , m_gpuProbe(std::make_unique<tinexus::common::ui::AsyncGpuProbe>())
{
    reloadAppearance();

    const QString settingsPath = QString::fromStdString(tinexus::common::settings_toml_path());
    const QFileInfo fi(settingsPath);
    if (!fi.absolutePath().isEmpty() && QDir(fi.absolutePath()).exists()) {
        m_settingsWatcher.addPath(fi.absolutePath());
    }
    if (QFile::exists(settingsPath)) {
        m_settingsWatcher.addPath(settingsPath);
    }
    auto handleWatch = [this, settingsPath, dir = fi.absolutePath()](const QString&) {
        if (QFile::exists(settingsPath) && !m_settingsWatcher.files().contains(settingsPath)) {
            m_settingsWatcher.addPath(settingsPath);
        }
        if (!dir.isEmpty() && QDir(dir).exists() && !m_settingsWatcher.directories().contains(dir)) {
            m_settingsWatcher.addPath(dir);
        }
        reloadAppearance();
    };
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, handleWatch);
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, handleWatch);

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.connect(
            tinexus::common::dbus::qservice::Settings(),
            tinexus::common::dbus::qpath::Settings(),
            tinexus::common::dbus::qinterface::Settings(),
            QStringLiteral("ThemeChanged"),
            this,
            SLOT(reloadAppearance()));
        bus.connect(
            tinexus::common::dbus::qservice::Settings(),
            tinexus::common::dbus::qpath::Settings(),
            tinexus::common::dbus::qinterface::Settings(),
            QStringLiteral("ConfigChanged"),
            this,
            SLOT(reloadAppearance()));
        bus.connect(
            tinexus::common::dbus::qservice::legacy::Settings(),
            tinexus::common::dbus::qpath::legacy::Settings(),
            tinexus::common::dbus::qinterface::legacy::Settings(),
            QStringLiteral("ThemeChanged"),
            this,
            SLOT(reloadAppearance()));
        bus.connect(
            tinexus::common::dbus::qservice::legacy::Settings(),
            tinexus::common::dbus::qpath::legacy::Settings(),
            tinexus::common::dbus::qinterface::legacy::Settings(),
            QStringLiteral("ConfigChanged"),
            this,
            SLOT(reloadAppearance()));
    }

    // Populate every fast field synchronously before the first frame so there
    // is no "Unknown" flash. Only Graphics (on cache miss/stale) and
    // Virtualization run asynchronously via short-lived helper processes.
    loadFastFields(true);
    startSlowProbes(false);
}

AboutBridge::~AboutBridge() {
    if (m_virtTimer) {
        m_virtTimer->stop();
    }
    if (m_virtProc) {
        m_virtProc->disconnect(this);
        if (m_virtProc->state() != QProcess::NotRunning) {
            m_virtProc->kill();
            m_virtProc->waitForFinished(300);
        }
    }
    if (m_gpuProbe) {
        m_gpuProbe->cancel();
    }
}

void AboutBridge::reloadAppearance() {
    const auto state = tinexus::common::load_appearance_settings();
    const QString primary = QString::fromStdString(state.accent_color);
    const QString btnText = QString::fromStdString(state.accent_btn_text);
    if (m_darkMode == state.dark_mode &&
        m_accentIndex == state.accent_index &&
        m_accentColor == primary &&
        m_accentBtnText == btnText &&
        m_reducedMotion == state.reduced_motion) {
        return;
    }
    m_darkMode = state.dark_mode;
    m_accentIndex = state.accent_index;
    m_accentColor = primary;
    m_accentBtnText = btnText;
    m_reducedMotion = state.reduced_motion;
    emit appearanceChanged();
}

void AboutBridge::setThemeOverrideForTest(bool dark) {
    const auto& var = tinexus::common::accent_variant(m_accentIndex, dark);
    m_darkMode = dark;
    m_accentColor = QString::fromLatin1(var.primary);
    m_accentBtnText = QString::fromLatin1(var.btn_text);
    emit appearanceChanged();
}

void AboutBridge::refresh() {
    loadFastFields(true);
    startSlowProbes(true);
}

void AboutBridge::refreshDynamic() {
    loadFastFields(false);
}

void AboutBridge::loadFastFields(bool includeStaticHardware) {
    ProbeSnapshot snap = collect_snapshot(includeStaticHardware);

    if (snap.has_static) {
        m_osTitle = snap.os_title;
        m_baseSystem = snap.base_system;
        m_releaseVersion = snap.release_version;
        m_releaseCodename = snap.release_codename;
        m_releaseChannel = snap.release_channel;
        m_releaseSummary = snap.release_summary;
        m_deviceHostname = snap.hostname;
        m_osType = snap.os_type;
        m_osArch = snap.os_arch;
        m_kernelVersion = snap.kernel_version;
        m_windowingSystem = snap.windowing_system;
        m_compositorInfo = snap.compositor_info;
        m_hardwareModel = snap.hardware_model;

        m_cpuModel = QString::fromStdString(snap.cpu.model);
        m_cpuDisplayName = QString::fromStdString(snap.cpu.display_name);
        m_cpuCores = snap.cpu.threads;
        m_cpuPhysicalCores = snap.cpu.physical_cores;
        m_cpuTopologyText = QString::fromStdString(snap.cpu.topology);
        m_cpuFrequencyText = QString::fromStdString(snap.cpu.frequency);
        m_cpuCacheText = QString::fromStdString(snap.cpu.cache);
        m_cpuSteppingText = QString::fromStdString(snap.cpu.stepping);
        m_cpuMicrocodeText = QString::fromStdString(snap.cpu.microcode);

        m_displayName = snap.display_name;
        m_displayResolution = snap.display_resolution;
        m_displayRefreshRate = snap.display_refresh_rate;
        m_displayScale = snap.display_scale;
        m_displayRenderer = snap.display_renderer;
        m_displaySummary = snap.display_summary;
        emit displayInfoChanged();
    }

    m_memInfo = snap.mem_info;
    m_memUsedText = snap.mem_used_text;
    m_memTotalText = snap.mem_total_text;
    m_memUsedPercent = snap.mem_used_pct;

    m_storageMount = QString::fromStdString(snap.storage.mount_point);
    m_storageDevice = QString::fromStdString(snap.storage.device);
    m_storageFsType = QString::fromStdString(snap.storage.fs_type);
    m_storageIsLiveOverlay = snap.storage.is_live_overlay;
    m_storageTotalText = QString::fromStdString(snap.storage.total_text);
    m_storageUsedText = QString::fromStdString(snap.storage.used_text);
    m_storageFreeText = QString::fromStdString(snap.storage.free_text);
    m_storageSummary = QString::fromStdString(snap.storage.summary);
    m_storageUsedPct = snap.storage.used_ratio;
    m_storageUsedPercent = snap.storage.used_percent;

    m_services = snap.services;
    m_activeServicesCount = snap.active_services;
    m_totalServicesCount = snap.total_services;

    m_isLoading = false;
    emit systemInfoChanged();
    emit storageInfoChanged();
    emit servicesChanged();
    emit loadingChanged();
}

void AboutBridge::startSlowProbes(bool forceGpuRefresh) {
    const auto cfg = tinexus::common::ui::AsyncGpuProbe::defaultConfig();
    if (!forceGpuRefresh) {
        const QString cached = tinexus::common::ui::AsyncGpuProbe::tryReadFreshCache(cfg);
        if (!cached.isEmpty()) {
            m_graphicsInfo = cached;
            emit systemInfoChanged();
        } else {
            m_graphicsInfo = QStringLiteral("Detecting\u2026");
            emit systemInfoChanged();
            m_isRefreshing = true;
            emit loadingChanged();
            m_gpuProbe->startAsync(cfg, [this](const QString& gpuText) {
                m_graphicsInfo = gpuText;
                m_isRefreshing = (m_virtProc && m_virtProc->state() != QProcess::NotRunning);
                emit systemInfoChanged();
                emit loadingChanged();
            });
        }
    } else if (!m_gpuProbe->isRunning()) {
        const QString cached = tinexus::common::ui::AsyncGpuProbe::tryReadFreshCache(cfg);
        if (!cached.isEmpty()) {
            m_graphicsInfo = cached;
            emit systemInfoChanged();
        } else {
            if (m_graphicsInfo.isEmpty() || m_graphicsInfo == QStringLiteral("Unknown")) {
                m_graphicsInfo = QStringLiteral("Detecting\u2026");
            }
            m_isRefreshing = true;
            emit loadingChanged();
            emit systemInfoChanged();
            m_gpuProbe->startAsync(cfg, [this](const QString& gpuText) {
                m_graphicsInfo = gpuText;
                m_isRefreshing = (m_virtProc && m_virtProc->state() != QProcess::NotRunning);
                emit systemInfoChanged();
                emit loadingChanged();
            });
        }
    }

    startVirtualizationProbe();
}

void AboutBridge::startVirtualizationProbe() {
    if (m_virtProc && m_virtProc->state() != QProcess::NotRunning) {
        return;
    }
    static const QString kVirtBin = QStringLiteral("/usr/bin/systemd-detect-virt");
    if (!QFileInfo::exists(kVirtBin)) {
        m_virtualization = QStringLiteral("Unknown");
        emit systemInfoChanged();
        return;
    }

    if (m_virtualization.isEmpty() || m_virtualization == QStringLiteral("Unknown")) {
        m_virtualization = QStringLiteral("Detecting\u2026");
    }
    m_isRefreshing = true;
    emit systemInfoChanged();
    emit loadingChanged();

    m_virtProc = std::make_unique<QProcess>();
    m_virtTimer = std::make_unique<QTimer>();
    m_virtTimer->setSingleShot(true);

    QProcess* procPtr = m_virtProc.get();
    QTimer* timerPtr = m_virtTimer.get();

    auto finishVirt = [this, procPtr, timerPtr](bool timedOut, int, QProcess::ExitStatus exitStatus) {
        if (m_virtProc.get() != procPtr) return;
        if (timerPtr) timerPtr->stop();

        QString result = QStringLiteral("Unknown");
        if (!timedOut && exitStatus == QProcess::NormalExit) {
            const QString out = QString::fromUtf8(procPtr->readAllStandardOutput()).trimmed();
            if (out.isEmpty() || out.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0) {
                result = QStringLiteral("None");
            } else {
                result = out.toUpper();
            }
        } else if (procPtr->state() != QProcess::NotRunning) {
            procPtr->kill();
            procPtr->waitForFinished(200);
        }

        m_virtProc.release()->deleteLater();
        if (m_virtTimer) {
            m_virtTimer.release()->deleteLater();
        }
        m_virtualization = result;
        m_isRefreshing = (m_gpuProbe && m_gpuProbe->isRunning());
        emit systemInfoChanged();
        emit loadingChanged();
    };

    connect(procPtr, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [finishVirt](int code, QProcess::ExitStatus st) mutable {
                finishVirt(false, code, st);
            });
    connect(procPtr, &QProcess::errorOccurred,
            this, [finishVirt](QProcess::ProcessError err) mutable {
                if (err == QProcess::FailedToStart) {
                    finishVirt(false, -1, QProcess::CrashExit);
                }
            });
    connect(timerPtr, &QTimer::timeout,
            this, [finishVirt]() mutable {
                finishVirt(true, -1, QProcess::CrashExit);
            });

    procPtr->setProcessChannelMode(QProcess::SeparateChannels);
    procPtr->start(kVirtBin, {});
    timerPtr->start(800);
}

void AboutBridge::copyToClipboard(const QString& text, const QString& label) {
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
    emit toastRequested(QStringLiteral("%1 copied to clipboard").arg(label));
}

void AboutBridge::copyVersionString() {
    copyToClipboard(m_releaseSummary, QStringLiteral("Version"));
}

void AboutBridge::copyProcessorDetails() {
    const QString text = QStringLiteral(
        "Processor : %1\n"
        "Topology  : %2\n"
        "Frequency : %3\n"
        "Cache     : %4\n"
        "Stepping  : %5\n"
        "Microcode : %6")
        .arg(m_cpuModel, m_cpuTopologyText, m_cpuFrequencyText, m_cpuCacheText, m_cpuSteppingText, m_cpuMicrocodeText);
    copyToClipboard(text, QStringLiteral("Processor details"));
}

void AboutBridge::copyHardwareDetails() {
    const QString text = QStringLiteral(
        "Hardware Model : %1\n"
        "Virtualization : %2\n"
        "Processor      : %3\n"
        "Memory         : %4\n"
        "Graphics       : %5\n"
        "Display        : %6\n"
        "Storage        : %7")
        .arg(m_hardwareModel, m_virtualization, m_cpuDisplayName, m_memInfo, m_graphicsInfo, m_displaySummary, m_storageSummary);
    copyToClipboard(text, QStringLiteral("Hardware details"));
}

void AboutBridge::copyDisplayDetails() {
    const QString text = QStringLiteral(
        "Connector        : %1\n"
        "Resolution       : %2\n"
        "Refresh Rate     : %3\n"
        "Display Scale    : %4\n"
        "Graphics         : %5\n"
        "Renderer         : %6\n"
        "Compositor       : %7\n"
        "Windowing System : %8")
        .arg(m_displayName, m_displayResolution, m_displayRefreshRate, m_displayScale,
             m_graphicsInfo, m_displayRenderer, m_compositorInfo, m_windowingSystem);
    copyToClipboard(text, QStringLiteral("Display details"));
}

void AboutBridge::copyStorageDetails() {
    const QString text = QStringLiteral(
        "Mount Point : %1\n"
        "Device      : %2\n"
        "Filesystem  : %3\n"
        "Capacity    : %4\n"
        "Used        : %5\n"
        "Available   : %6")
        .arg(m_storageMount, m_storageDevice, m_storageFsType, m_storageTotalText, m_storageUsedText, m_storageFreeText);
    copyToClipboard(text, QStringLiteral("Storage details"));
}

QString AboutBridge::buildSystemReportText() const {
    QString out;
    out += QStringLiteral("%1 System Report (%2)\n").arg(m_osTitle, m_releaseSummary);
    out += QStringLiteral("==================================================\n");
    out += QStringLiteral("Device Name      : %1\n").arg(m_deviceHostname);
    out += QStringLiteral("Operating System : %1\n").arg(m_osTitle);
    out += QStringLiteral("Base System      : %1\n").arg(m_baseSystem);
    out += QStringLiteral("Release          : %1\n").arg(m_releaseSummary);
    out += QStringLiteral("OS Type          : %1 (%2)\n").arg(m_osType, m_osArch);
    out += QStringLiteral("Kernel           : %1\n").arg(m_kernelVersion);
    out += QStringLiteral("Windowing System : %1\n").arg(m_windowingSystem);
    out += QStringLiteral("Compositor       : %1\n").arg(m_compositorInfo);
    out += QStringLiteral("Hardware Model   : %1\n").arg(m_hardwareModel);
    out += QStringLiteral("Virtualization   : %1\n").arg(m_virtualization);
    out += QStringLiteral("License          : %1\n\n").arg(licenseSummary());

    out += QStringLiteral("Processor        : %1\n").arg(m_cpuModel);
    out += QStringLiteral("Cores / Threads  : %1\n").arg(m_cpuTopologyText);
    out += QStringLiteral("Frequency        : %1\n").arg(m_cpuFrequencyText);
    out += QStringLiteral("Cache            : %1\n").arg(m_cpuCacheText);
    out += QStringLiteral("Family/Stepping  : %1\n").arg(m_cpuSteppingText);
    out += QStringLiteral("Microcode        : %1\n\n").arg(m_cpuMicrocodeText);

    out += QStringLiteral("Memory           : %1\n").arg(m_memInfo);
    out += QStringLiteral("Graphics         : %1\n").arg(m_graphicsInfo);
    out += QStringLiteral("Display          : %1 (%2)\n").arg(m_displaySummary, m_displayName);
    out += QStringLiteral("Renderer         : %1\n").arg(m_displayRenderer);
    out += QStringLiteral("Root Storage     : %1 (%2 on %3)\n\n").arg(m_storageSummary, m_storageFsType, m_storageDevice);

    out += QStringLiteral("Supervised Services (%1/%2 active):\n").arg(m_activeServicesCount).arg(m_totalServicesCount);
    for (const auto& item : m_services) {
        const auto m = item.toMap();
        out += QStringLiteral("  - %1: %2 (%3)\n")
            .arg(m.value(QStringLiteral("name")).toString(),
                 m.value(QStringLiteral("status")).toString(),
                 m.value(QStringLiteral("pidText")).toString());
    }
    return out;
}

void AboutBridge::copySystemReport() {
    copyToClipboard(buildSystemReportText(), QStringLiteral("System report"));
}

void AboutBridge::launchSystemReport() {
    log::info("[About] Launching System Monitor...");
    if (!QProcess::startDetached(QStringLiteral("tinexus-monitor"), {})) {
        emit toastRequested(QStringLiteral("Could not launch System Monitor"));
    }
}

void AboutBridge::launchSoftwareUpdate() {
    log::info("[About] Opening Settings software update check...");
    const QStringList args = {
        QStringLiteral("--page"), QStringLiteral("about"), QStringLiteral("--check-updates")
    };
    if (!QProcess::startDetached(QStringLiteral("tinexus-settings-ui"), args)) {
        emit toastRequested(QStringLiteral("Could not launch Settings"));
    }
}

bool AboutBridge::openSupportLink(const QString& target) {
    static const QString kRepoBase = QStringLiteral("https://github.com/itzabhishekgour/tinexus-os");
    static const QStringList kAllowedDocs = {
        QStringLiteral("docs/ARCHITECTURE.md"),
        QStringLiteral("docs/COMPONENTS.md"),
        QStringLiteral("docs/BUILDING.md"),
        QStringLiteral("docs/THIRD_PARTY_LICENSES.md"),
        QStringLiteral("docs/KNOWN_ISSUES.md"),
    };

    const QString trimmed = target.trimmed();
    QUrl url;

    if (trimmed == kRepoBase || trimmed.startsWith(kRepoBase + QLatin1Char('/'))) {
        url = QUrl(trimmed);
    } else if (kAllowedDocs.contains(trimmed)) {
        const QString fileName = QFileInfo(trimmed).fileName();
        const QStringList localCandidates = {
            QDir::current().filePath(trimmed),
            QStringLiteral("/usr/share/doc/tinexus/") + fileName,
            QStringLiteral("/usr/share/tinexus/docs/") + fileName,
        };
        for (const QString& cand : localCandidates) {
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) {
                url = QUrl::fromLocalFile(cand);
                break;
            }
        }
        if (!url.isValid()) {
            url = QUrl(kRepoBase + QStringLiteral("/blob/main/") + trimmed);
        }
    } else {
        log::warn("[About] Rejected unsupported link target");
        return false;
    }

    if (!QDesktopServices::openUrl(url)) {
        emit toastRequested(QStringLiteral("Could not open link"));
        return false;
    }
    return true;
}

} // namespace tinexus::about
