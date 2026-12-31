// SPDX-License-Identifier: GPL-2.0-or-later
#include "AboutController.hpp"
#include <common/AudioUtils.hpp>
#include <common/DisplayUtils.hpp>
#include <common/PlatformServices.hpp>
#include <common/version.hpp>
#include <common/logger.hpp>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSet>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <sys/utsname.h>
#include "common/MemoryInfo.hpp"
#include <cmath>
#include <sys/statvfs.h>
#include <unistd.h>
#include <pwd.h>
#include <fstream>
#include <sstream>
#include <thread>

namespace tinexus::settings_ui {

AboutController::AboutController(QObject* parent)
    : QObject(parent)
    , m_gpuProbe(std::make_unique<tinexus::common::ui::AsyncGpuProbe>())
{
    m_platformVersion = QString::fromUtf8(tinexus::VERSION_STRING.data(), tinexus::VERSION_STRING.size());
    refreshUserInfo();
    refreshSystemReport();
}

AboutController::~AboutController() {
    m_uiDispatch->invalidate();
    if (m_gpuProbe) {
        m_gpuProbe->cancel();
    }
}

void AboutController::refreshUserInfo() {
    uid_t uid = ::getuid();
    struct passwd* pw = ::getpwuid(uid);

    if (pw) {
        m_currentUserName = QString::fromLatin1(pw->pw_name);
        QString gecos = QString::fromLocal8Bit(pw->pw_gecos);
        auto comma = gecos.indexOf(',');
        if (comma != -1) {
            gecos = gecos.left(comma);
        }
        gecos = gecos.trimmed();
        m_currentUserRealName = !gecos.isEmpty() ? gecos : m_currentUserName;
    } else {
        const char* u = std::getenv("USER");
        m_currentUserName = u ? QString::fromLatin1(u) : QStringLiteral("tinexus");
        m_currentUserRealName = m_currentUserName;
    }

    QStringList parts = m_currentUserRealName.split(' ', Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
        m_userInitials = QString(parts[0].at(0).toUpper()) + QString(parts[1].at(0).toUpper());
    } else if (!parts.isEmpty() && !parts[0].isEmpty()) {
        m_userInitials = parts[0].left(2).toUpper();
    } else {
        m_userInitials = QStringLiteral("TX");
    }

    emit userInfoChanged();
}

namespace {
QString readAptSuiteFromSources(const QString& sourcesPath = QStringLiteral("/etc/apt/sources.list.d/tinexus.sources")) {
    QFile f(sourcesPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    const QString txt = QString::fromUtf8(f.readAll());
    for (const QString& rawLine : txt.split(QLatin1Char('\n'))) {
        const QString line = rawLine.trimmed();
        if (line.startsWith(QLatin1Char('#')) || line.isEmpty()) continue;
        if (line.startsWith(QStringLiteral("Suites:"), Qt::CaseInsensitive)) {
            const QString val = line.mid(7).trimmed();
            const QStringList parts = val.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (!parts.isEmpty()) return parts.first();
        }
    }
    return {};
}
QString readSysfsTrimmed(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

QString cleanHardwareModelString(const QString& vendor, const QString& product) {
    const auto isPlaceholder = [](const QString& s) {
        const QString low = s.toLower();
        return s.isEmpty() ||
               low == QStringLiteral("to be filled by o.e.m.") ||
               low == QStringLiteral("system product name") ||
               low == QStringLiteral("system manufacturer") ||
               low == QStringLiteral("default string") ||
               low == QStringLiteral("none");
    };
    const bool vOk = !isPlaceholder(vendor);
    const bool pOk = !isPlaceholder(product);
    QString cleanProd = pOk ? product.trimmed() : QString();
    // Trim duplicated "_SKU" tail when the suffix repeats an existing token (e.g. "Model ABC_ABC")
    const qsizetype under = cleanProd.indexOf(QLatin1Char('_'));
    if (under > 0) {
        const QString left = cleanProd.left(under).trimmed();
        const QString right = cleanProd.mid(under + 1).trimmed();
        if (!right.isEmpty() && left.contains(right, Qt::CaseInsensitive)) {
            cleanProd = left;
        }
    }
    if (vOk && !cleanProd.isEmpty()) {
        if (cleanProd.startsWith(vendor, Qt::CaseInsensitive)) return cleanProd;
        const QString firstVendorToken = vendor.section(QLatin1Char(' '), 0, 0);
        if (firstVendorToken.size() >= 3 &&
            cleanProd.startsWith(firstVendorToken.left(std::min<qsizetype>(4, firstVendorToken.size())), Qt::CaseInsensitive)) {
            return cleanProd;
        }
        return vendor + QLatin1Char(' ') + cleanProd;
    }
    if (!cleanProd.isEmpty()) return cleanProd;
    if (vOk) return vendor;
    return {};
}

QString readHardwareModel() {
    const QString vendor = readSysfsTrimmed(QStringLiteral("/sys/class/dmi/id/sys_vendor"));
    const QString product = readSysfsTrimmed(QStringLiteral("/sys/class/dmi/id/product_name"));
    return cleanHardwareModelString(vendor, product);
}

QString formatCpuDisplayName(const QString& raw) {
    QString s = raw.trimmed();
    s.replace(QStringLiteral("(R)"), QStringLiteral("\u00AE"));
    s.replace(QStringLiteral("(r)"), QStringLiteral("\u00AE"));
    s.replace(QStringLiteral("(TM)"), QStringLiteral("\u2122"));
    s.replace(QStringLiteral("(tm)"), QStringLiteral("\u2122"));
    const qsizetype cpuTag = s.indexOf(QStringLiteral(" CPU @ "));
    if (cpuTag > 0) {
        s = s.left(cpuTag).trimmed();
    }
    return s;
}

QString formatKhzAsGhz(const QString& rawKhz) {
    bool ok = false;
    const qlonglong khz = rawKhz.trimmed().toLongLong(&ok);
    if (!ok || khz <= 0) return {};
    const double ghz = static_cast<double>(khz) / 1000000.0;
    return QStringLiteral("%1 GHz").arg(QString::number(ghz, 'f', 2));
}

QString readCpuFrequencyText() {
    const QString baseStr = formatKhzAsGhz(readSysfsTrimmed(QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/base_frequency")));
    const QString maxStr = formatKhzAsGhz(readSysfsTrimmed(QStringLiteral("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq")));
    if (!baseStr.isEmpty() && !maxStr.isEmpty()) {
        if (baseStr == maxStr) return baseStr;
        return QStringLiteral("%1 Base · %2 Max").arg(baseStr, maxStr);
    }
    if (!maxStr.isEmpty()) return QStringLiteral("%1 Max").arg(maxStr);
    if (!baseStr.isEmpty()) return baseStr;
    return {};
}

QString formatCacheSize(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.endsWith(QLatin1Char('K'), Qt::CaseInsensitive) || s.endsWith(QStringLiteral("KB"), Qt::CaseInsensitive)) {
        QString num = s;
        while (!num.isEmpty() && !num.back().isDigit()) num.chop(1);
        bool ok = false;
        const double kb = num.trimmed().toDouble(&ok);
        if (ok && kb >= 1024.0) {
            const double mib = kb / 1024.0;
            const int decimals = (std::fabs(mib - std::round(mib)) < 0.05) ? 0 : 1;
            return QStringLiteral("%1 MiB").arg(QString::number(mib, 'f', decimals));
        }
        if (ok && kb > 0.0) {
            return QStringLiteral("%1 KiB").arg(QString::number(kb, 'f', 0));
        }
    }
    return s;
}

QString readCpuCacheText(const QString& fallbackProcCache) {
    QString l2, l3;
    QDir cacheDir(QStringLiteral("/sys/devices/system/cpu/cpu0/cache"));
    if (cacheDir.exists()) {
        const QStringList entries = cacheDir.entryList({QStringLiteral("index*")}, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString& entry : entries) {
            const QString base = cacheDir.filePath(entry);
            const QString level = readSysfsTrimmed(base + QStringLiteral("/level"));
            const QString size = formatCacheSize(readSysfsTrimmed(base + QStringLiteral("/size")));
            if (size.isEmpty()) continue;
            if (level == QStringLiteral("2") && l2.isEmpty()) l2 = QStringLiteral("%1 L2").arg(size);
            else if (level == QStringLiteral("3") && l3.isEmpty()) l3 = QStringLiteral("%1 L3").arg(size);
        }
    }
    if (!l3.isEmpty() && !l2.isEmpty()) return QStringLiteral("%1 · %2").arg(l2, l3);
    if (!l3.isEmpty()) return l3;
    if (!l2.isEmpty()) return l2;
    return formatCacheSize(fallbackProcCache);
}

QString detectVirtualization() {
    if (!QFileInfo::exists(QStringLiteral("/usr/bin/systemd-detect-virt"))) return {};
    QProcess p;
    p.start(QStringLiteral("/usr/bin/systemd-detect-virt"), {});
    if (!p.waitForFinished(800)) {
        p.kill();
        return {};
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 ||
        out.isEmpty() || out.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0) {
        return {};
    }
    return out.toUpper();
}

QString detectWindowingSystem() {
    const QString sess = QString::fromLocal8Bit(qgetenv("XDG_SESSION_TYPE")).trimmed().toLower();
    if (sess == QStringLiteral("wayland") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        return QStringLiteral("Wayland");
    }
    if (sess == QStringLiteral("x11") || !qEnvironmentVariableIsEmpty("DISPLAY")) {
        return QStringLiteral("X11");
    }
    if (!sess.isEmpty()) {
        return sess.left(1).toUpper() + sess.mid(1);
    }
    return QStringLiteral("Unknown");
}

QString detectOsType(const QString& machine) {
    if (machine == QStringLiteral("x86_64") || machine == QStringLiteral("aarch64") ||
        machine == QStringLiteral("amd64") || machine == QStringLiteral("arm64") ||
        machine == QStringLiteral("ppc64le") || machine == QStringLiteral("riscv64") ||
        machine == QStringLiteral("s390x") || machine.endsWith(QStringLiteral("64"))) {
        return QStringLiteral("64-bit");
    }
    if (machine.isEmpty()) return {};
    return QStringLiteral("32-bit");
}
} // namespace

void AboutController::refreshSystemInfo() {
    const QString pretty_os = QString::fromStdString(hardware::DisplayUtils::get_os_pretty_name());
    m_osName = pretty_os;
    m_windowingSystem = detectWindowingSystem();
    m_hardwareModel = readHardwareModel();
    m_virtualization = detectVirtualization();

    struct utsname uts;
    if (uname(&uts) == 0) {
        const QString sysname = QString::fromLatin1(uts.sysname);
        const QString release = QString::fromLatin1(uts.release);
        const QString machine = QString::fromLatin1(uts.machine);
        m_kernelRelease = release;
        m_osArch = machine;
        m_kernelVersion = QStringLiteral("%1 %2").arg(sysname, release);
        m_osType = detectOsType(machine);
        m_osVersion = QStringLiteral("%1 • %2 (%3)").arg(pretty_os, m_kernelVersion, machine);
        m_deviceHostname = QString::fromLatin1(uts.nodename);
    } else {
        m_kernelRelease = QString();
        m_osArch = QString();
        m_kernelVersion = QString();
        m_osType = QString();
        m_osVersion = pretty_os;
        m_deviceHostname = QString();
    }

    QString relVer = m_platformVersion;
    QString relCode;
    QString relChan;
    QFile relFile(QStringLiteral("/etc/tinexus/release"));
    if (relFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString relTxt = QString::fromUtf8(relFile.readAll());
        for (const QString& l : relTxt.split(QLatin1Char('\n'))) {
            if (l.startsWith(QStringLiteral("VERSION="))) {
                const QString v = l.mid(8).trimmed().remove(QLatin1Char('"'));
                if (!v.isEmpty()) relVer = v;
            } else if (l.startsWith(QStringLiteral("CODENAME="))) {
                relCode = l.mid(9).trimmed().remove(QLatin1Char('"'));
            } else if (l.startsWith(QStringLiteral("CHANNEL="))) {
                relChan = l.mid(8).trimmed().remove(QLatin1Char('"'));
            }
        }
    }
    const QString liveSuite = readAptSuiteFromSources();
    if (!liveSuite.isEmpty()) {
        relChan = liveSuite;
    }
    if (!relChan.isEmpty()) {
        relChan[0] = relChan[0].toUpper();
    }
    m_releaseCodename = relCode;
    m_releaseChannel = relChan;
    QString formattedRel = relVer;
    if (!relCode.isEmpty()) formattedRel += QStringLiteral(" (%1)").arg(relCode);
    if (!relChan.isEmpty()) formattedRel += QStringLiteral(" • %1").arg(relChan);
    m_osReleaseVersion = formattedRel;

    const auto mem = tinexus::common::read_memory_info();
    if (mem.valid) {
        int pct = static_cast<int>(std::llround(mem.used_percent()));
        m_memUsedPercent = std::clamp(pct, 0, 100);
        m_memUsedText = QStringLiteral("%1 GiB").arg(QString::number(mem.used_gib(), 'f', 1));
        m_memTotalText = QStringLiteral("%1 GiB").arg(QString::number(mem.total_gib(), 'f', 1));
        m_memInfo = QStringLiteral("%1 GiB / %2 GiB (%3% used)").arg(QString::number(mem.used_gib(), 'f', 1), QString::number(mem.total_gib(), 'f', 1), QString::number(pct));
    } else {
        m_memUsedPercent = 0;
        m_memUsedText = QString();
        m_memTotalText = QStringLiteral("Unknown");
        m_memInfo = QStringLiteral("Unknown RAM");
    }

    int cpuCount = 0;
    m_cpuModel.clear();
    m_cpuPhysicalCores = 0;
    m_cpuTopologyText.clear();
    m_cpuFrequencyText.clear();
    m_cpuCacheText.clear();
    m_cpuSteppingText.clear();
    m_cpuMicrocodeText.clear();

    QSet<QString> uniqueCores;
    QString curPhysId = QStringLiteral("0");
    QString curCoreId;
    QString cpuFamily, cpuModelNum, cpuStepping, procCache, procMhz;
    std::ifstream cpuinfo("/proc/cpuinfo");
    if (cpuinfo.is_open()) {
        std::string line;
        auto valueAfterColon = [](const std::string& l) -> QString {
            const auto colon = l.find(':');
            return (colon != std::string::npos) ? QString::fromStdString(l.substr(colon + 1)).trimmed() : QString();
        };
        while (std::getline(cpuinfo, line)) {
            if (line.starts_with("processor")) {
                ++cpuCount;
                curPhysId = QStringLiteral("0");
                curCoreId.clear();
            } else if (m_cpuModel.isEmpty() && (line.starts_with("model name") || line.starts_with("Hardware"))) {
                m_cpuModel = valueAfterColon(line);
            } else if (cpuFamily.isEmpty() && line.starts_with("cpu family")) {
                cpuFamily = valueAfterColon(line);
            } else if (cpuModelNum.isEmpty() && line.starts_with("model\t")) {
                cpuModelNum = valueAfterColon(line);
            } else if (cpuStepping.isEmpty() && line.starts_with("stepping")) {
                cpuStepping = valueAfterColon(line);
            } else if (m_cpuMicrocodeText.isEmpty() && line.starts_with("microcode")) {
                m_cpuMicrocodeText = valueAfterColon(line);
            } else if (procCache.isEmpty() && line.starts_with("cache size")) {
                procCache = valueAfterColon(line);
            } else if (procMhz.isEmpty() && line.starts_with("cpu MHz")) {
                procMhz = valueAfterColon(line);
            } else if (line.starts_with("physical id")) {
                curPhysId = valueAfterColon(line);
            } else if (line.starts_with("core id")) {
                curCoreId = valueAfterColon(line);
                if (!curCoreId.isEmpty()) {
                    uniqueCores.insert(curPhysId + QLatin1Char(':') + curCoreId);
                }
            }
        }
    }
    if (cpuCount <= 0) {
        cpuCount = static_cast<int>(std::thread::hardware_concurrency());
    }
    m_cpuCores = cpuCount;
    m_cpuPhysicalCores = static_cast<int>(uniqueCores.size());
    if (m_cpuPhysicalCores > 0 && m_cpuCores > 0) {
        m_cpuTopologyText = QStringLiteral("%1 %2 · %3 %4")
                                .arg(m_cpuPhysicalCores)
                                .arg(m_cpuPhysicalCores == 1 ? QStringLiteral("Core") : QStringLiteral("Cores"))
                                .arg(m_cpuCores)
                                .arg(m_cpuCores == 1 ? QStringLiteral("Thread") : QStringLiteral("Threads"));
    } else if (m_cpuCores > 0) {
        m_cpuTopologyText = QStringLiteral("%1 %2")
                                .arg(m_cpuCores)
                                .arg(m_cpuCores == 1 ? QStringLiteral("Thread") : QStringLiteral("Threads"));
    }

    m_cpuFrequencyText = readCpuFrequencyText();
    if (m_cpuFrequencyText.isEmpty() && !procMhz.isEmpty()) {
        bool ok = false;
        const double mhz = procMhz.toDouble(&ok);
        if (ok && mhz > 0.0) {
            m_cpuFrequencyText = QStringLiteral("%1 GHz").arg(QString::number(mhz / 1000.0, 'f', 2));
        }
    }
    m_cpuCacheText = readCpuCacheText(procCache);

    QStringList idParts;
    if (!cpuFamily.isEmpty()) idParts << QStringLiteral("Family %1").arg(cpuFamily);
    if (!cpuModelNum.isEmpty()) idParts << QStringLiteral("Model %1").arg(cpuModelNum);
    if (!cpuStepping.isEmpty()) idParts << QStringLiteral("Stepping %1").arg(cpuStepping);
    m_cpuSteppingText = idParts.join(QStringLiteral(" · "));

    if (m_cpuModel.isEmpty()) m_cpuModel = QStringLiteral("Unknown Processor");
    m_cpuDisplayName = formatCpuDisplayName(m_cpuModel);

    bool rootIsOverlay = false;
    std::ifstream mounts("/proc/mounts");
    std::string mline;
    while (std::getline(mounts, mline)) {
        std::istringstream mss(mline);
        std::string src, dst, fstype;
        if (mss >> src >> dst >> fstype && dst == "/") {
            if (fstype == "overlay" || fstype == "tmpfs") rootIsOverlay = true;
            break;
        }
    }

    struct statvfs vfs;
    if (statvfs("/", &vfs) == 0) {
        const double total_bytes = static_cast<double>(vfs.f_blocks) * static_cast<double>(vfs.f_frsize);
        const double free_bytes = static_cast<double>(vfs.f_bfree) * static_cast<double>(vfs.f_frsize);
        const double avail_bytes = static_cast<double>(vfs.f_bavail) * static_cast<double>(vfs.f_frsize);
        const double used_bytes = total_bytes - free_bytes;
        const double gib = 1024.0 * 1024.0 * 1024.0;
        const double total_gib = total_bytes / gib;
        const double used_gib = used_bytes / gib;
        const double avail_gib = avail_bytes / gib;
        if (rootIsOverlay) {
            const double usedMb = used_bytes / (1024.0 * 1024.0);
            m_diskUsedPercent = total_gib > 0.0 ? std::clamp(static_cast<int>(std::llround((used_gib / total_gib) * 100.0)), 0, 100) : 0;
            m_diskUsedText = QStringLiteral("%1 MiB").arg(QString::number(static_cast<int>(std::llround(usedMb))));
            m_diskFreeText = QStringLiteral("%1 GiB").arg(QString::number(avail_gib, 'f', 1));
            m_diskCapacityText = QStringLiteral("%1 GiB (Live)").arg(QString::number(total_gib, 'f', 1));
            m_storageInfo = QStringLiteral("Live Session RAM (%1 MiB / %2 GiB)").arg(QString::number(static_cast<int>(std::llround(usedMb))), QString::number(total_gib, 'f', 1));
        } else {
            const int pct = total_gib > 0.0 ? static_cast<int>(std::llround((used_gib / total_gib) * 100.0)) : 0;
            m_diskUsedPercent = std::clamp(pct, 0, 100);
            m_diskUsedText = QStringLiteral("%1 GiB").arg(QString::number(used_gib, 'f', 1));
            m_diskFreeText = QStringLiteral("%1 GiB").arg(QString::number(avail_gib, 'f', 1));
            m_diskCapacityText = QStringLiteral("%1 GiB").arg(QString::number(total_gib, 'f', 1));
            m_storageInfo = QStringLiteral("%1 GiB / %2 GiB (%3% used · %4 GiB free)")
                                .arg(QString::number(used_gib, 'f', 1),
                                     QString::number(total_gib, 'f', 1),
                                     QString::number(pct),
                                     QString::number(avail_gib, 'f', 1));
        }
    } else {
        m_diskUsedPercent = 0;
        m_diskUsedText = QString();
        m_diskFreeText = QString();
        m_diskCapacityText = QStringLiteral("Unknown");
        m_storageInfo = QStringLiteral("Unknown Storage");
    }

    auto disp = hardware::DisplayUtils::get_primary_display();
    if (disp.connected && !disp.formatted_line.empty()) {
        m_displayInfo = QString::fromStdString(disp.formatted_line);
    } else if (!disp.resolution.empty() && disp.resolution != "unknown") {
        m_displayInfo = QStringLiteral("%1 @ %2Hz").arg(QString::fromStdString(disp.resolution), QString::fromStdString(disp.refresh_rate));
    } else {
        m_displayInfo = QStringLiteral("Primary Display (Native Output)");
    }

    const auto gpuCfg = tinexus::common::ui::AsyncGpuProbe::defaultConfig();
    const QString cachedGpu = tinexus::common::ui::AsyncGpuProbe::tryReadFreshCache(gpuCfg);
    if (!cachedGpu.isEmpty()) {
        m_graphicsEngine = cachedGpu;
        m_gpuProbeAttempted = true;
    } else if (!m_gpuProbeAttempted && (!m_gpuProbe || !m_gpuProbe->isRunning())) {
        m_gpuProbeAttempted = true;
        m_graphicsEngine = QStringLiteral("Detecting\u2026");
        if (m_gpuProbe) {
            m_gpuProbe->startAsync(gpuCfg, [this](const QString& gpuText) {
                m_graphicsEngine = gpuText;
                emit aboutInfoChanged();
                rebuildSystemReportText();
            });
        }
    }
    m_compositorInfo = QString::fromStdString(hardware::DisplayUtils::get_compositor_version_string());

    emit aboutInfoChanged();
}

void AboutController::refreshSystemReport() {
    refreshSystemInfo();
    rebuildSystemReportText();
}

void AboutController::rebuildSystemReportText() {
    const std::string report_title = hardware::DisplayUtils::get_os_pretty_name();
    std::ostringstream rep;
    rep << report_title << " System Report (Build " << m_platformVersion.toStdString() << ")\n"
        << "==================================================\n"
        << "OS Name     : " << m_osName.toStdString() << "\n"
        << "OS Type     : " << m_osType.toStdString() << "\n"
        << "Kernel      : " << m_kernelVersion.toStdString() << "\n"
        << "Windowing   : " << m_windowingSystem.toStdString() << "\n";
    if (!m_hardwareModel.isEmpty()) {
        rep << "Model       : " << m_hardwareModel.toStdString() << "\n";
    }
    if (!m_virtualization.isEmpty()) {
        rep << "Virtualize  : " << m_virtualization.toStdString() << "\n";
    }
    rep << "Processor   : " << m_cpuModel.toStdString()
        << (m_cpuCores > 0 ? (" × " + std::to_string(m_cpuCores)) : "") << "\n"
        << "Memory      : " << m_memInfo.toStdString() << "\n"
        << "Root Storage: " << m_storageInfo.toStdString() << "\n"
        << "Display     : " << m_displayInfo.toStdString() << "\n"
        << "Graphics    : " << m_graphicsEngine.toStdString() << "\n"
        << "Renderer    : " << hardware::DisplayUtils::get_renderer_backend_string() << "\n"
        << "Compositor  : " << m_compositorInfo.toStdString() << "\n\n"
        << "Audio Outputs:\n";
    for (const auto& sink : hardware::AudioUtils::get_output_devices()) {
        rep << "  - " << sink << "\n";
    }
    rep << "\nPlatform Daemons:\n";
    for (const auto& svc : tinexus::platform::PlatformServices::query_supervised_services()) {
        rep << "  - " << svc.name << ": " << svc.status_str << "\n";
    }
    m_systemReportText = QString::fromStdString(rep.str());
    emit systemReportChanged();
}

void AboutController::copySystemReport() {
    refreshSystemReport();
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(m_systemReportText);
    }
    emit toastRequested(QStringLiteral("System diagnostic report copied to clipboard"), false);
}

void AboutController::copyVersionString() {
    if (m_osReleaseVersion.isEmpty()) return;
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(m_osReleaseVersion);
    }
    emit toastRequested(QStringLiteral("Version & build copied to clipboard"), false);
}

void AboutController::copySoftwareDetails() {
    refreshSystemInfo();
    std::ostringstream out;
    if (!m_deviceHostname.isEmpty())  out << "Device Name      : " << m_deviceHostname.toStdString() << "\n";
    if (!m_osName.isEmpty())          out << "Operating System : " << m_osName.toStdString() << "\n";
    if (!m_osType.isEmpty())          out << "OS Type          : " << m_osType.toStdString() << "\n";
    if (!m_osReleaseVersion.isEmpty())out << "Version & Channel: " << m_osReleaseVersion.toStdString() << "\n";
    if (!m_kernelVersion.isEmpty())   out << "Kernel           : " << m_kernelVersion.toStdString() << "\n";
    if (!m_windowingSystem.isEmpty()) out << "Windowing System : " << m_windowingSystem.toStdString() << "\n";
    if (!m_compositorInfo.isEmpty())  out << "Compositor       : " << m_compositorInfo.toStdString() << "\n";
    if (!m_virtualization.isEmpty())  out << "Virtualization   : " << m_virtualization.toStdString() << "\n";
    out << "License          : GPL-2.0-or-later / Apache-2.0\n";
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(QString::fromStdString(out.str()).trimmed());
    }
    emit toastRequested(QStringLiteral("Software details copied to clipboard"), false);
}

void AboutController::copyHardwareDetails() {
    refreshSystemInfo();
    std::ostringstream out;
    if (!m_hardwareModel.isEmpty())  out << "Hardware Model : " << m_hardwareModel.toStdString() << "\n";
    if (!m_memInfo.isEmpty())        out << "Memory         : " << m_memInfo.toStdString() << "\n";
    if (!m_storageInfo.isEmpty())    out << "Storage        : " << m_storageInfo.toStdString() << "\n";
    if (!m_graphicsEngine.isEmpty()) out << "Graphics       : " << m_graphicsEngine.toStdString() << "\n";
    if (!m_displayInfo.isEmpty())    out << "Display        : " << m_displayInfo.toStdString() << "\n";
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(QString::fromStdString(out.str()).trimmed());
    }
    emit toastRequested(QStringLiteral("Hardware details copied to clipboard"), false);
}

void AboutController::copyProcessorDetails() {
    refreshSystemInfo();
    std::ostringstream out;
    if (!m_cpuModel.isEmpty())         out << "Model           : " << m_cpuModel.toStdString() << "\n";
    if (!m_cpuTopologyText.isEmpty())  out << "Cores & Threads : " << m_cpuTopologyText.toStdString() << "\n";
    if (!m_osArch.isEmpty())           out << "Architecture    : " << m_osArch.toStdString() << "\n";
    if (!m_cpuFrequencyText.isEmpty()) out << "Clock Speed     : " << m_cpuFrequencyText.toStdString() << "\n";
    if (!m_cpuCacheText.isEmpty())     out << "Cache           : " << m_cpuCacheText.toStdString() << "\n";
    if (!m_cpuSteppingText.isEmpty())  out << "Identifier      : " << m_cpuSteppingText.toStdString() << "\n";
    if (!m_cpuMicrocodeText.isEmpty()) out << "Microcode       : " << m_cpuMicrocodeText.toStdString() << "\n";
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(QString::fromStdString(out.str()).trimmed());
    }
    emit toastRequested(QStringLiteral("Processor details copied to clipboard"), false);
}

void AboutController::checkForUpdates() {
    if (m_updateChecking || m_updateInstalling) return;
    m_updateChecking = true;
    m_updatesAvailable = 0;
    m_updateStatus = QStringLiteral("Refreshing APT package indexes...");
    emit updateStateChanged();

    auto dispatch = m_uiDispatch;
    const QString fallbackVer = m_platformVersion;
    std::thread([dispatch, fallbackVer]() {
        const bool hasPkexec = QFileInfo::exists(QStringLiteral("/usr/bin/pkexec"));
        const bool hasHelper = QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-apt-refresh"));
        if (!hasPkexec || !hasHelper) {
            const QString errMsg = !hasPkexec
                ? QStringLiteral("Cannot check for updates: /usr/bin/pkexec is missing")
                : QStringLiteral("Cannot check for updates: /usr/bin/tinexus-apt-refresh is missing");
            dispatch->post<AboutController>([errMsg](AboutController* s) {
                s->m_updateChecking = false;
                s->m_updatesAvailable = 0;
                s->m_updateStatus = errMsg;
                emit s->updateStateChanged();
                emit s->toastRequested(errMsg, true);
            });
            return;
        }
        {
            QProcess upd;
            upd.start(QStringLiteral("/usr/bin/pkexec"),
                      {QStringLiteral("/usr/bin/tinexus-apt-refresh")});
            if (!upd.waitForFinished(30000)) {
                upd.kill();
                upd.waitForFinished(1000);
                const QString errMsg = QStringLiteral("No connection to the update server (request timed out). Check your internet connection and try again.");
                dispatch->post<AboutController>([errMsg](AboutController* s) {
                    s->m_updateChecking = false;
                    s->m_updatesAvailable = 0;
                    s->m_updateStatus = errMsg;
                    emit s->updateStateChanged();
                    emit s->toastRequested(errMsg, true);
                });
                return;
            }
            const QString updOut = QString::fromUtf8(upd.readAllStandardOutput()) + QLatin1Char('\n') +
                                   QString::fromUtf8(upd.readAllStandardError());
            const QString updLow = updOut.toLower();
            const bool looksOffline =
                updLow.contains(QLatin1String("temporary failure resolving")) ||
                updLow.contains(QLatin1String("could not resolve")) ||
                updLow.contains(QLatin1String("failed to fetch")) ||
                updLow.contains(QLatin1String("could not connect")) ||
                updLow.contains(QLatin1String("unable to connect")) ||
                updLow.contains(QLatin1String("network is unreachable")) ||
                updLow.contains(QLatin1String("no route to host")) ||
                updLow.contains(QLatin1String("connection timed out")) ||
                updLow.contains(QLatin1String("connection refused"));
            if (upd.exitStatus() != QProcess::NormalExit || upd.exitCode() != 0) {
                const int rc = upd.exitCode();
                const bool cancelled = (rc == 126 || rc == 127);
                const QString errMsg = cancelled
                    ? QStringLiteral("Update check cancelled")
                    : (looksOffline
                        ? QStringLiteral("No connection to the update server. Check your internet connection and try again.")
                        : QStringLiteral("Failed to refresh package lists (exit %1)").arg(rc));
                dispatch->post<AboutController>([errMsg, cancelled](AboutController* s) {
                    s->m_updateChecking = false;
                    s->m_updatesAvailable = 0;
                    s->m_updateStatus = errMsg;
                    emit s->updateStateChanged();
                    emit s->toastRequested(errMsg, !cancelled);
                });
                return;
            }
            if (looksOffline) {
                const QString errMsg = QStringLiteral("No connection to the update server. Check your internet connection and try again.");
                dispatch->post<AboutController>([errMsg](AboutController* s) {
                    s->m_updateChecking = false;
                    s->m_updatesAvailable = 0;
                    s->m_updateStatus = errMsg;
                    emit s->updateStateChanged();
                    emit s->toastRequested(errMsg, true);
                });
                return;
            }
        }

        QProcess apt;
        apt.start(QStringLiteral("/usr/bin/apt-get"),
                  {QStringLiteral("-s"), QStringLiteral("-q"), QStringLiteral("--with-new-pkgs"), QStringLiteral("upgrade")});
        QString msg;
        bool isErr = false;
        int avail = 0;
        if (!apt.waitForFinished(8000)) {
            apt.kill();
            msg = QStringLiteral("Package manager timed out");
            isErr = true;
        } else {
            const QString out = QString::fromUtf8(apt.readAllStandardOutput());
            int tinexusPkgs = 0;
            for (const QString& line : out.split(QLatin1Char('\n'))) {
                if (line.startsWith(QStringLiteral("Inst "))) {
                    ++avail;
                    if (line.contains(QStringLiteral("tinexus-"))) {
                        ++tinexusPkgs;
                    }
                }
            }
            if (avail > 0) {
                if (tinexusPkgs > 0) {
                    msg = QStringLiteral("%1 updates available (%2 Tinexus OS + %3 system)")
                              .arg(avail).arg(tinexusPkgs).arg(avail - tinexusPkgs);
                } else {
                    msg = QStringLiteral("%1 system package update(s) available").arg(avail);
                }
            } else {
                QString coreVer;
                QFile rel(QStringLiteral("/etc/tinexus/release"));
                if (rel.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    const QString txt = QString::fromUtf8(rel.readAll());
                    for (const QString& line : txt.split(QLatin1Char('\n'))) {
                        if (line.startsWith(QStringLiteral("VERSION="))) {
                            coreVer = line.mid(8).trimmed().remove(QLatin1Char('"'));
                            break;
                        }
                    }
                }
                if (coreVer.isEmpty()) {
                    QProcess dpkg;
                    dpkg.start(QStringLiteral("/usr/bin/dpkg-query"),
                               {QStringLiteral("-f"), QStringLiteral("${Version}\n"), QStringLiteral("-W"), QStringLiteral("tinexus-core")});
                    if (dpkg.waitForFinished(2000) && dpkg.exitCode() == 0) {
                        coreVer = QString::fromUtf8(dpkg.readAllStandardOutput()).trimmed();
                    }
                }
                if (coreVer.isEmpty()) coreVer = fallbackVer;
                msg = coreVer.isEmpty()
                    ? QStringLiteral("Tinexus OS is up to date")
                    : QStringLiteral("Tinexus OS is up to date (v%1)").arg(coreVer);
            }
        }
        dispatch->post<AboutController>([msg, isErr, avail](AboutController* s) {
            s->m_updateChecking = false;
            s->m_updatesAvailable = avail;
            s->m_updateStatus = msg;
            emit s->updateStateChanged();
            emit s->toastRequested(msg, isErr);
        });
    }).detach();
}

void AboutController::installUpdates() {
    if (m_updateChecking || m_updateInstalling) return;
    m_updateInstalling = true;
    m_updateStatus = QStringLiteral("Installing updates via APT...");
    emit updateStateChanged();

    auto dispatch = m_uiDispatch;
    const int prevUpdates = m_updatesAvailable;
    std::thread([dispatch, prevUpdates]() {
        const bool hasPkexec = QFileInfo::exists(QStringLiteral("/usr/bin/pkexec"));
        const bool hasHelper = QFileInfo::exists(QStringLiteral("/usr/bin/tinexus-apt-upgrade"));
        if (!hasPkexec || !hasHelper) {
            const QString errMsg = !hasPkexec
                ? QStringLiteral("Cannot install updates: /usr/bin/pkexec is missing")
                : QStringLiteral("Cannot install updates: /usr/bin/tinexus-apt-upgrade is missing");
            dispatch->post<AboutController>([errMsg](AboutController* s) {
                s->m_updateInstalling = false;
                s->m_updateStatus = errMsg;
                emit s->updateStateChanged();
                emit s->toastRequested(errMsg, true);
            });
            return;
        }
        QProcess upg;
        upg.start(QStringLiteral("/usr/bin/pkexec"),
                  {QStringLiteral("/usr/bin/tinexus-apt-upgrade")});
        QString msg;
        bool isErr = false;
        int remaining = prevUpdates;
        if (!upg.waitForFinished(300000)) {
            upg.kill();
            msg = QStringLiteral("Update installation timed out");
            isErr = true;
        } else if (upg.exitCode() == 0) {
            msg = QStringLiteral("Updates installed successfully — restart recommended");
            remaining = 0;
        } else if (upg.exitCode() == 126 || upg.exitCode() == 127) {
            msg = QStringLiteral("Authentication cancelled");
            isErr = true;
        } else {
            msg = QStringLiteral("Update failed (exit %1)").arg(upg.exitCode());
            isErr = true;
        }
        dispatch->post<AboutController>([msg, isErr, remaining](AboutController* s) {
            s->m_updateInstalling = false;
            s->m_updatesAvailable = remaining;
            s->m_updateStatus = msg;
            emit s->updateStateChanged();
            emit s->toastRequested(msg, isErr);
        });
    }).detach();
}

void AboutController::setDeviceHostname(const QString& newName) {
    if (m_hostnameChanging) return;
    const QString cleaned = newName.trimmed();
    static const QRegularExpression kValidHostname(QStringLiteral("^[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?$"));
    if (cleaned.isEmpty() || cleaned.size() > 63 || !kValidHostname.match(cleaned).hasMatch()) {
        emit toastRequested(QStringLiteral("Invalid device name (use letters, digits, and '-', max 63 chars)"), true);
        return;
    }
    if (cleaned == m_deviceHostname) {
        return;
    }

    QDBusConnection sysBus = QDBusConnection::systemBus();
    if (!sysBus.isConnected()) {
        emit toastRequested(QStringLiteral("Cannot change device name: system D-Bus is unavailable"), true);
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.hostname1"),
        QStringLiteral("/org/freedesktop/hostname1"),
        QStringLiteral("org.freedesktop.hostname1"),
        QStringLiteral("SetStaticHostname"));
    msg << cleaned << true; // interactive=true for polkit authorization

    m_hostnameChanging = true;
    emit hostnameChangingChanged();

    QDBusPendingCall call = sysBus.asyncCall(msg, 60000);
    auto* watcher = new QDBusPendingCallWatcher(call, this);
    QPointer<AboutController> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, cleaned](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (!self) return;
        self->m_hostnameChanging = false;
        emit self->hostnameChangingChanged();

        QDBusPendingReply<> reply = *w;
        if (reply.isError()) {
            const QString errName = reply.error().name();
            const QString errMsg = reply.error().message();
            const bool cancelled = errName.contains(QLatin1String("AccessDenied")) ||
                                   errMsg.contains(QLatin1String("cancel"), Qt::CaseInsensitive) ||
                                   errMsg.contains(QLatin1String("not authorized"), Qt::CaseInsensitive);
            emit self->toastRequested(
                cancelled
                    ? QStringLiteral("Device name change cancelled")
                    : QStringLiteral("Failed to change device name: %1").arg(errMsg),
                true);
            return;
        }

        self->m_deviceHostname = cleaned;
        emit self->aboutInfoChanged();
        emit self->toastRequested(QStringLiteral("Device name updated to %1").arg(cleaned), false);
    });
}

} // namespace tinexus::settings_ui
