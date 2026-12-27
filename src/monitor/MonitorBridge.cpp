// SPDX-License-Identifier: GPL-2.0-or-later
#include "MonitorBridge.hpp"
#include "common/AppearanceUtils.hpp"
#include "common/DBusNames.hpp"
#include "common/RuntimePaths.hpp"
#include "common/logger.hpp"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtDBus/QDBusConnection>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include <dirent.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <thread>

namespace tinexus::monitor {

namespace {

QString resolveRuntimeSocketPath() {
    std::string dir = tinexus::common::RuntimePaths::get_user_runtime_dir() + "/tinexus";
    return QString::fromStdString(dir + "/runtime.sock");
}

// Queries tinexus-serviced runtime.sock (non-blocking 150ms connect + read loop up to 64 KB).
std::string queryServicedSocket(const std::string& command) {
    const std::string sockPath = resolveRuntimeSocketPath().toStdString();
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) return {};

    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sockPath.size() >= sizeof(addr.sun_path)) {
        close(fd);
        return {};
    }
    std::strncpy(addr.sun_path, sockPath.c_str(), sizeof(addr.sun_path) - 1);

    int crc = connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr));
    if (crc != 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return {};
        }
        struct pollfd cpfd{fd, POLLOUT, 0};
        if (poll(&cpfd, 1, 150) <= 0 || !(cpfd.revents & POLLOUT)) {
            close(fd);
            return {};
        }
        int soErr = 0;
        socklen_t soLen = sizeof(soErr);
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &soLen) != 0 || soErr != 0) {
            close(fd);
            return {};
        }
    }

    size_t sent = 0;
    while (sent < command.size()) {
        ssize_t wn = send(fd, command.data() + sent, command.size() - sent, MSG_NOSIGNAL);
        if (wn > 0) {
            sent += static_cast<size_t>(wn);
        } else if (wn < 0 && errno == EAGAIN) {
            struct pollfd wpfd{fd, POLLOUT, 0};
            if (poll(&wpfd, 1, 150) <= 0) break;
        } else {
            close(fd);
            return {};
        }
    }

    constexpr size_t kMaxRespBytes = 65536;
    std::string resp;
    char buf[4096];
    while (resp.size() < kMaxRespBytes) {
        struct pollfd pfd{fd, POLLIN, 0};
        int pr = poll(&pfd, 1, 180);
        if (pr <= 0) break;
        if (pfd.revents & POLLIN) {
            ssize_t n = recv(fd, buf, std::min(sizeof(buf), kMaxRespBytes - resp.size()), 0);
            if (n > 0) {
                resp.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                break;
            }
        } else {
            break;
        }
    }
    close(fd);
    return resp;
}

std::vector<tinexus::platform::ServiceInfo> collectServicesWithCapabilities() {
    auto svcs = tinexus::platform::PlatformServices::query_supervised_services();
    const std::string statusOut = queryServicedSocket("status\n");
    if (!statusOut.empty()) {
        std::istringstream iss(statusOut);
        std::string line;
        while (std::getline(iss, line)) {
            std::istringstream ls(line);
            std::string svcId;
            if (!(ls >> svcId) || svcId == "SERVICE" || svcId.rfind("---", 0) == 0) continue;
            for (auto& s : svcs) {
                if (s.id == svcId && !s.is_protected) {
                    // Only non-critical units explicitly managed in serviced's DependencyGraph can restart
                    s.can_restart = (svcId != "session" && svcId != "comp" && svcId != "serviced");
                }
            }
        }
    }
    return svcs;
}

QString readCpuFreqStr() {
    std::ifstream cpufreq("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq");
    long khz = 0;
    if (cpufreq >> khz && khz > 0) {
        return QString::asprintf("%.2f GHz", static_cast<double>(khz) / 1000000.0);
    }
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line)) {
        if (line.rfind("cpu MHz", 0) == 0) {
            auto colon = line.find(':');
            if (colon != std::string::npos) {
                try {
                    const double mhz = std::stod(line.substr(colon + 1));
                    if (mhz > 0.0) {
                        return QString::asprintf("%.2f GHz", mhz / 1000.0);
                    }
                } catch (...) {}
            }
            break;
        }
    }
    return {};
}

QString readUptimeStr() {
    std::ifstream upf("/proc/uptime");
    double upSec = 0.0;
    if (!(upf >> upSec) || upSec < 0.0) {
        return {};
    }
    const long long totalMins = static_cast<long long>(upSec) / 60;
    const long long days = totalMins / (24 * 60);
    const long long hrs = (totalMins / 60) % 24;
    const long long mins = totalMins % 60;
    if (days > 0) {
        return QStringLiteral("%1d %2h").arg(days).arg(hrs);
    }
    if (hrs > 0) {
        return QStringLiteral("%1h %2m").arg(hrs).arg(mins);
    }
    return QStringLiteral("%1m").arg(std::max<long long>(1, mins));
}

} // namespace

MonitorBridge::MonitorBridge(QObject* parent)
    : QObject(parent)
    , m_selfPid(getpid())
    , m_currentUid(geteuid())
{
    std::ifstream cpuinfo("/proc/cpuinfo");
    if (cpuinfo.is_open()) {
        std::string line;
        while (std::getline(cpuinfo, line)) {
            if (line.rfind("model name", 0) == 0 || line.rfind("Hardware", 0) == 0) {
                auto colon = line.find(':');
                if (colon != std::string::npos) {
                    m_cpuModel = QString::fromStdString(line.substr(colon + 2)).trimmed();
                    break;
                }
            }
        }
    }
    if (m_cpuModel.isEmpty()) {
        m_cpuModel = QStringLiteral("x86_64 Multi-Core Processor");
    }

    m_cpuModel.remove(QStringLiteral("(R)"));
    m_cpuModel.remove(QStringLiteral("(TM)"));
    m_cpuModel.remove(QStringLiteral("CPU "));
    m_cpuModel = m_cpuModel.simplified();

    // Synchronous initial baseline so first frame and live contract tests have data immediately
    refreshSync(true, true);

    reloadAppearance();
    const QString settingsFile = QString::fromStdString(tinexus::common::settings_toml_path());
    const QString settingsDir = QFileInfo(settingsFile).absolutePath();
    if (QDir(settingsDir).exists()) {
        m_settingsWatcher.addPath(settingsDir);
    }
    if (QFile::exists(settingsFile)) {
        m_settingsWatcher.addPath(settingsFile);
    }
    connect(&m_settingsWatcher, &QFileSystemWatcher::fileChanged, this, [this, settingsFile](const QString&) {
        reloadAppearance();
        if (QFile::exists(settingsFile) && !m_settingsWatcher.files().contains(settingsFile)) {
            m_settingsWatcher.addPath(settingsFile);
        }
    });
    connect(&m_settingsWatcher, &QFileSystemWatcher::directoryChanged, this, [this, settingsFile](const QString&) {
        reloadAppearance();
        if (QFile::exists(settingsFile) && !m_settingsWatcher.files().contains(settingsFile)) {
            m_settingsWatcher.addPath(settingsFile);
        }
    });

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        const QString primarySvc = tinexus::common::dbus::qservice::Settings();
        const QString primaryPath = tinexus::common::dbus::qpath::Settings();
        const QString primaryIface = tinexus::common::dbus::qinterface::Settings();
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(primarySvc, primaryPath, primaryIface, QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
        const QString legacySvc = tinexus::common::dbus::qservice::legacy::Settings();
        const QString legacyPath = tinexus::common::dbus::qpath::legacy::Settings();
        const QString legacyIface = tinexus::common::dbus::qinterface::legacy::Settings();
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ThemeChanged"), this, SLOT(reloadAppearance()));
        bus.connect(legacySvc, legacyPath, legacyIface, QStringLiteral("ConfigChanged"), this, SLOT(reloadAppearance()));
    }

    // Persistent worker thread eliminates clone()/join() overhead every refresh tick
    m_workerThread = std::jthread([this]() {
        while (true) {
            CollectOptions opts{};
            bool needServices = false;
            {
                std::unique_lock<std::mutex> lock(m_workerMutex);
                m_workerCv.wait(lock, [this]() { return m_workerStop || m_workerPending; });
                if (m_workerStop) return;
                opts = m_workerOpts;
                needServices = m_workerNeedServices;
                m_workerPending = false;
            }
            SystemSnapshot snap = ResourceMonitor::instance().collect_snapshot(opts);
            std::vector<tinexus::platform::ServiceInfo> svcs;
            if (needServices) {
                svcs = collectServicesWithCapabilities();
            }
            if (m_workerStop) return;
            QPointer<MonitorBridge> self(this);
            auto refreshingFlag = m_refreshing;
            QMetaObject::invokeMethod(self, [self, refreshingFlag, snap = std::move(snap), svcs = std::move(svcs), opts, needServices]() {
                refreshingFlag->store(false);
                if (!self) return;
                self->applySnapshot(snap, opts);
                if (needServices) {
                    self->applyServicesList(svcs);
                }
            }, Qt::QueuedConnection);
        }
    });

    // Async follow-up sample shortly after startup so initial CPU/Disk/Net deltas aren't stuck at 0%
    QTimer::singleShot(180, this, &MonitorBridge::refresh);
}

MonitorBridge::~MonitorBridge() {
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_workerStop = true;
    }
    m_workerCv.notify_all();
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

void MonitorBridge::reloadAppearance() {
    const auto st = tinexus::common::load_appearance_settings();
    const bool nextDark = st.dark_mode;
    const QString nextAccent = QString::fromStdString(st.accent_color);
    const int nextIndex = st.accent_index;
    const QString nextBtnText = QString::fromStdString(st.accent_btn_text);
    if (m_darkMode != nextDark || m_accentColor != nextAccent ||
        m_accentIndex != nextIndex || m_accentBtnText != nextBtnText) {
        m_darkMode = nextDark;
        m_accentColor = nextAccent;
        m_accentIndex = nextIndex;
        m_accentBtnText = nextBtnText;
        emit appearanceChanged();
    }
}

void MonitorBridge::setActiveTab(int tab) {
    if (m_activeTab != tab) {
        m_activeTab = tab;
        emit activeTabChanged();
        refresh();
    }
}

void MonitorBridge::setIsVisible(bool v) {
    if (m_isVisible != v) {
        m_isVisible = v;
        emit isVisibleChanged();
        if (m_isVisible) {
            refresh();
        }
    }
}

void MonitorBridge::appendRing(QVariantList& ring, qreal value, int maxLen) {
    ring.append(value);
    while (ring.size() > maxLen) {
        ring.removeFirst();
    }
}

void MonitorBridge::refreshSync(bool collectProcs, bool collectServices) {
    CollectOptions opts{true, true, collectProcs};
    SystemSnapshot snap = ResourceMonitor::instance().collect_snapshot(opts);
    applySnapshot(snap, opts);
    if (collectServices) {
        applyServicesList(collectServicesWithCapabilities());
    }
}

void MonitorBridge::refresh() {
    if (!m_isVisible) {
        return; // Zero CPU polling while window is hidden or minimized
    }
    if (m_refreshing->exchange(true)) {
        return;
    }

    // Collect lightweight hardware summary for visible sidebar sparklines + detail view,
    // and collect full process list / serviced list only for the active tab.
    const CollectOptions opts{
        true,
        true,
        (m_activeTab == 0) || m_cachedProcesses.empty()
    };
    const bool needServices = (m_activeTab == 2);
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_workerOpts = opts;
        m_workerNeedServices = needServices;
        m_workerPending = true;
    }
    m_workerCv.notify_one();
}

void MonitorBridge::applySnapshot(const SystemSnapshot& snap, const CollectOptions& opts) {
    bool telChanged = false;

    // 1. CPU & Thermal
    if (opts.cpu) {
        const qreal nextCpu = snap.cpu_aggregate_usage_percent;
        const int nextCores = std::max(1, static_cast<int>(snap.cpu_cores.size()));
        if (std::abs(m_cpuUsage - nextCpu) >= 0.05 || m_cpuCoresCount != nextCores) {
            m_cpuUsage = nextCpu;
            m_cpuCoresCount = nextCores;
            telChanged = true;
        }
    }
    if (opts.hardware) {
        telChanged = true;
        m_cpuTemperature = snap.cpu_temperature_c;
        m_cpuTemperatureStr = (snap.cpu_temperature_c > 0.0f)
            ? QString::asprintf("%.0f°C", static_cast<double>(snap.cpu_temperature_c))
            : QString();
        m_cpuFreqStr = readCpuFreqStr();
        m_uptimeStr = readUptimeStr();
        appendRing(m_cpuHistory, m_cpuUsage);

        const size_t coreCount = snap.cpu_cores.size();
        if (m_coreHistoryRings.size() != coreCount) {
            m_coreHistoryRings.resize(coreCount);
        }
        for (size_t ci = 0; ci < coreCount; ++ci) {
            const qreal corePct = static_cast<qreal>(snap.cpu_cores[ci].usage_percent);
            appendRing(m_coreHistoryRings[ci], corePct);
        }
        if (m_activeTab == 1) {
            m_coreUsages.clear();
            m_coreUsages.reserve(static_cast<int>(coreCount));
            m_coreHistories.clear();
            m_coreHistories.reserve(static_cast<int>(coreCount));
            for (size_t ci = 0; ci < coreCount; ++ci) {
                const auto& c = snap.cpu_cores[ci];
                QVariantMap cm;
                cm[QStringLiteral("core")] = static_cast<int>(c.core_id);
                cm[QStringLiteral("usage")] = static_cast<qreal>(c.usage_percent);
                m_coreUsages.append(cm);
                m_coreHistories.append(QVariant(m_coreHistoryRings[ci]));
            }
        }

        // 2. Memory
        const auto& mem = snap.memory;
        m_memUsedBytes = mem.used_ram_bytes;
        m_memTotalBytes = mem.total_ram_bytes;
        m_memSwapTotalBytes = mem.total_swap_bytes;
        m_memUsedGb = formatBytes(mem.used_ram_bytes);
        m_memTotalGb = formatBytes(mem.total_ram_bytes);
        m_memCachedGb = formatBytes(mem.cached_bytes + mem.buffers_bytes + mem.sreclaimable_bytes);
        m_memSwapUsedGb = formatBytes(mem.used_swap_bytes);
        m_memSwapTotalGb = formatBytes(mem.total_swap_bytes);
        m_memUsagePct = (mem.total_ram_bytes > 0)
            ? (static_cast<qreal>(mem.used_ram_bytes) / static_cast<qreal>(mem.total_ram_bytes)) * 100.0
            : 0.0;
        appendRing(m_memHistory, m_memUsagePct);

        // 3. Disk I/O & Root Filesystem Capacity
        const auto& disk = snap.disk;
        m_diskReadBytesSec = disk.read_bytes_sec;
        m_diskWriteBytesSec = disk.write_bytes_sec;
        m_diskReadRate = formatRate(disk.read_bytes_sec);
        m_diskWriteRate = formatRate(disk.write_bytes_sec);
        m_diskTotalRate = formatRate(disk.read_bytes_sec + disk.write_bytes_sec);
        m_diskIops = disk.iops;
        m_rootTotalBytes = disk.root_total_bytes;
        m_rootTotalGb = formatBytes(disk.root_total_bytes);
        m_rootUsedGb = formatBytes(disk.root_used_bytes);
        m_rootAvailGb = formatBytes(disk.root_free_bytes);
        m_rootUsagePct = (disk.root_total_bytes > 0)
            ? (static_cast<qreal>(disk.root_used_bytes) / static_cast<qreal>(disk.root_total_bytes)) * 100.0
            : 0.0;
        const qreal readKb = static_cast<qreal>(disk.read_bytes_sec) / 1024.0;
        const qreal writeKb = static_cast<qreal>(disk.write_bytes_sec) / 1024.0;
        appendRing(m_diskReadHistory, readKb);
        appendRing(m_diskWriteHistory, writeKb);
        appendRing(m_diskHistory, readKb + writeKb);

        // 4. Network I/O
        const auto& net = snap.network;
        m_netRxBytesSec = net.rx_bytes_sec;
        m_netTxBytesSec = net.tx_bytes_sec;
        m_netRxRate = formatRate(net.rx_bytes_sec);
        m_netTxRate = formatRate(net.tx_bytes_sec);
        m_netTotalRate = formatRate(net.rx_bytes_sec + net.tx_bytes_sec);
        m_netConnected = !net.active_interface.empty();
        m_netActiveInterface = QString::fromStdString(net.active_interface);
        const qreal rxKb = static_cast<qreal>(net.rx_bytes_sec) / 1024.0;
        const qreal txKb = static_cast<qreal>(net.tx_bytes_sec) / 1024.0;
        appendRing(m_netRxHistory, rxKb);
        appendRing(m_netTxHistory, txKb);
        appendRing(m_netHistory, rxKb + txKb);

        // 5. GPU & Power
        const auto& gpu = snap.gpu;
        m_gpuVendor = QString::fromStdString(gpu.vendor);
        m_gpuDeviceName = QString::fromStdString(gpu.device_name);
        m_gpuDriver = QString::fromStdString(gpu.driver);
        m_gpuTelemetryStatus = QString::fromStdString(gpu.telemetry_status);
        m_gpuBusyPct = gpu.busy_percent;
        appendRing(m_gpuHistory, gpu.busy_percent >= 0.0f ? static_cast<qreal>(gpu.busy_percent) : 0.0);

        const auto& pwr = snap.power;
        m_hasBattery = pwr.has_battery;
        m_batteryPercent = pwr.battery_percent;
        m_powerStatus = QString::fromStdString(pwr.power_status);
        m_powerWatts = pwr.power_watts;
    }

    if (telChanged) {
        emit telemetryChanged();
    }
    if (opts.hardware) {
        emit historyChanged();
    }

    if (opts.processes) {
        const int prevTotal = m_totalProcessCount;
        m_cachedProcesses = snap.processes;
        m_totalProcessCount = static_cast<int>(m_cachedProcesses.size());
        updateProcessesList();
        if (prevTotal != m_totalProcessCount) {
            emit processesChanged();
        }
        refreshSelectionMeta();
    }
}

QVariantList MonitorBridge::processes() const {
    QVariantList out;
    const int n = m_processModel.rowCount();
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        out.append(m_processModel.get(i));
    }
    return out;
}

void MonitorBridge::updateProcessesList() {
    std::vector<const ProcessInfo*> filtered;
    filtered.reserve(m_cachedProcesses.size());

    const QString qLower = m_searchQuery.toLower().trimmed();

    for (const auto& proc : m_cachedProcesses) {
        if (m_category == 1 && proc.uid != m_currentUid) {
            continue;
        }
        if (m_category == 2 && !proc.is_system_daemon) {
            continue;
        }

        if (!qLower.isEmpty()) {
            const QString name = QString::fromStdString(proc.name).toLower();
            const QString cmd = QString::fromStdString(proc.cmdline).toLower();
            const QString pidStr = QString::number(proc.pid);
            if (!name.contains(qLower) && !cmd.contains(qLower) && !pidStr.contains(qLower)) {
                continue;
            }
        }

        filtered.push_back(&proc);
    }

    auto cmpProc = [this](const ProcessInfo* a, const ProcessInfo* b) {
        auto tie = [a, b](auto va, auto vb, bool asc) {
            if (va != vb) return asc ? (va < vb) : (va > vb);
            return a->pid < b->pid;
        };
        if (m_sortColumn == "name") return tie(a->name, b->name, m_sortAscending);
        if (m_sortColumn == "pid") return tie(a->pid, b->pid, m_sortAscending);
        if (m_sortColumn == "user") return tie(a->user, b->user, m_sortAscending);
        if (m_sortColumn == "memory") return tie(a->rss_bytes, b->rss_bytes, m_sortAscending);
        if (m_sortColumn == "disk") return tie(a->read_bytes_sec + a->write_bytes_sec, b->read_bytes_sec + b->write_bytes_sec, m_sortAscending);
        if (m_sortColumn == "state") return tie(a->state_str, b->state_str, m_sortAscending);
        return tie(a->cpu_percent, b->cpu_percent, m_sortAscending);
    };
    std::sort(filtered.begin(), filtered.end(), cmpProc);

    struct OrderedEntry {
        const ProcessInfo* proc;
        int depth{0};
    };
    std::vector<OrderedEntry> ordered;
    ordered.reserve(filtered.size());

    if (m_treeMode) {
        std::unordered_map<int, std::vector<const ProcessInfo*>> childrenMap;
        std::unordered_map<int, const ProcessInfo*> pidSet;
        childrenMap.reserve(filtered.size());
        pidSet.reserve(filtered.size());
        for (const ProcessInfo* p : filtered) {
            pidSet[p->pid] = p;
        }
        std::vector<const ProcessInfo*> roots;
        for (const ProcessInfo* p : filtered) {
            if (p->ppid > 0 && p->ppid != p->pid && pidSet.find(p->ppid) != pidSet.end()) {
                childrenMap[p->ppid].push_back(p);
            } else {
                roots.push_back(p);
            }
        }
        auto dfs = [&](auto& self, const ProcessInfo* node, int depth) -> void {
            ordered.push_back({node, std::min(depth, 6)});
            auto it = childrenMap.find(node->pid);
            if (it != childrenMap.end()) {
                for (const ProcessInfo* ch : it->second) {
                    self(self, ch, depth + 1);
                }
            }
        };
        for (const ProcessInfo* r : roots) {
            dfs(dfs, r, 0);
        }
    } else {
        for (const ProcessInfo* p : filtered) {
            ordered.push_back({p, 0});
        }
    }

    auto formatDiskCol = [](const ProcessInfo& proc) -> QString {
        if (!proc.has_io_permission) {
            return QStringLiteral("—");
        }
        return formatRate(proc.read_bytes_sec + proc.write_bytes_sec);
    };

    const int prevCount = m_processModel.rowCount();
    std::vector<ProcessRow> rows;
    rows.reserve(ordered.size());
    for (const auto& entry : ordered) {
        const ProcessInfo& proc = *entry.proc;
        ProcessRow row;
        row.pid = proc.pid;
        row.ppid = proc.ppid;
        row.startTime = static_cast<qulonglong>(proc.start_time_ticks);
        row.threads = static_cast<int>(proc.threads);
        row.treeDepth = entry.depth;
        row.name = QString::fromStdString(proc.name);
        row.cmdline = QString::fromStdString(proc.cmdline);
        row.iconName = QString::fromStdString(proc.icon_name);
        row.hasAppIcon = proc.has_app_icon;
        row.user = QString::fromStdString(proc.user);
        row.cpu = static_cast<double>(proc.cpu_percent);
        row.cpuStr = QString::asprintf("%.1f%%", static_cast<double>(proc.cpu_percent));
        row.rss = static_cast<qulonglong>(proc.rss_bytes);
        row.rssStr = formatBytes(proc.rss_bytes);
        row.diskRate = static_cast<qulonglong>(proc.read_bytes_sec + proc.write_bytes_sec);
        row.diskStr = formatDiskCol(proc);
        row.state = QString::fromStdString(proc.state_str);
        row.energyImpact = QString::fromStdString(proc.energy_impact);
        row.isSystem = proc.is_system_daemon;
        row.isProtected = proc.is_protected;
        row.requiresWarning = proc.requires_strong_warning;
        row.killPolicy = QString::fromStdString(proc.kill_policy);
        rows.push_back(std::move(row));
    }

    m_processModel.updateRows(std::move(rows));
    if (prevCount != m_processModel.rowCount()) {
        emit processesChanged();
    }
}

void MonitorBridge::applyServicesList(const std::vector<tinexus::platform::ServiceInfo>& svcs) {
    bool changed = (svcs.size() != m_cachedServices.size());
    if (!changed) {
        for (size_t i = 0; i < svcs.size(); ++i) {
            if (svcs[i].pid != m_cachedServices[i].pid ||
                svcs[i].active != m_cachedServices[i].active ||
                svcs[i].can_restart != m_cachedServices[i].can_restart) {
                changed = true;
                break;
            }
        }
    }
    if (!changed) return;

    m_services.clear();
    m_cachedServices = svcs;
    for (const auto& s : m_cachedServices) {
        QVariantMap map;
        map[QStringLiteral("id")] = QString::fromStdString(s.id);
        map[QStringLiteral("name")] = QString::fromStdString(s.name);
        map[QStringLiteral("role")] = QString::fromStdString(s.role);
        map[QStringLiteral("pid")] = s.pid;
        map[QStringLiteral("active")] = s.active;
        map[QStringLiteral("status")] = s.active ? QStringLiteral("ACTIVE") : QStringLiteral("STANDBY");
        map[QStringLiteral("pidStr")] = s.active ? QStringLiteral("PID %1").arg(s.pid) : QStringLiteral("Supervised");
        map[QStringLiteral("isProtected")] = s.is_protected;
        map[QStringLiteral("canRestart")] = s.can_restart;
        m_services.append(map);
    }
    emit servicesChanged();
}

void MonitorBridge::setSearchQuery(const QString& q) {
    if (m_searchQuery != q) {
        m_searchQuery = q;
        emit filterChanged();
        updateProcessesList();
    }
}

void MonitorBridge::setCategory(int cat) {
    if (m_category != cat) {
        m_category = cat;
        emit filterChanged();
        updateProcessesList();
    }
}

void MonitorBridge::setSortColumn(const QString& col) {
    if (m_sortColumn != col) {
        m_sortColumn = col;
        emit filterChanged();
        updateProcessesList();
    }
}

void MonitorBridge::setSortAscending(bool asc) {
    if (m_sortAscending != asc) {
        m_sortAscending = asc;
        emit filterChanged();
        updateProcessesList();
    }
}

void MonitorBridge::setTreeMode(bool enabled) {
    if (m_treeMode != enabled) {
        m_treeMode = enabled;
        emit filterChanged();
        updateProcessesList();
    }
}

void MonitorBridge::toggleSort(const QString& col) {
    if (m_sortColumn == col) {
        m_sortAscending = !m_sortAscending;
    } else {
        m_sortColumn = col;
        m_sortAscending = (col == "name" || col == "user");
    }
    emit filterChanged();
    updateProcessesList();
}

void MonitorBridge::setActionError(const QString& err) {
    if (m_actionError != err) {
        m_actionError = err;
        emit actionErrorChanged();
    }
}

void MonitorBridge::clearActionError() {
    setActionError(QString());
}

void MonitorBridge::refreshSelectionMeta() {
    if (m_selectedPid <= 0) return;
    for (const auto& proc : m_cachedProcesses) {
        if (proc.pid == m_selectedPid) {
            const QString nextName = QString::fromStdString(proc.name);
            const QString nextPolicy = QString::fromStdString(proc.kill_policy);
            const QString nextState = QString::fromStdString(proc.state_str);
            if (m_selectedProcessName != nextName || m_selectedIsProtected != proc.is_protected ||
                m_selectedRequiresWarning != proc.requires_strong_warning ||
                m_selectedKillPolicy != nextPolicy || m_selectedStartTime != proc.start_time_ticks ||
                m_selectedState != nextState) {
                m_selectedProcessName = nextName;
                m_selectedIsProtected = proc.is_protected;
                m_selectedRequiresWarning = proc.requires_strong_warning;
                m_selectedKillPolicy = nextPolicy;
                m_selectedStartTime = proc.start_time_ticks;
                m_selectedState = nextState;
                emit selectionChanged();
            }
            return;
        }
    }
}

void MonitorBridge::selectProcess(int pid) {
    if (m_selectedPid == pid) return;
    m_selectedPid = pid;
    m_selectedStartTime = 0;
    m_selectedProcessName.clear();
    m_selectedIsProtected = false;
    m_selectedRequiresWarning = false;
    m_selectedKillPolicy = QStringLiteral("allow");
    m_selectedState.clear();

    bool found = false;
    for (const auto& proc : m_cachedProcesses) {
        if (proc.pid == pid) {
            m_selectedProcessName = QString::fromStdString(proc.name);
            m_selectedStartTime = proc.start_time_ticks;
            m_selectedIsProtected = proc.is_protected;
            m_selectedRequiresWarning = proc.requires_strong_warning;
            m_selectedKillPolicy = QString::fromStdString(proc.kill_policy);
            m_selectedState = QString::fromStdString(proc.state_str);
            found = true;
            break;
        }
    }
    if (!found && pid > 0) {
        ProcessController::read_process_starttime(pid, m_selectedStartTime);
        std::string exe_base, cmd_base, comm;
        tinexus::platform::PlatformServices::read_pid_names(pid, exe_base, cmd_base, comm);
        const auto pol = tinexus::platform::PlatformServices::classify_kill_policy(
            pid, exe_base, cmd_base, comm, m_selfPid);
        m_selectedProcessName = QString::fromStdString(!exe_base.empty() ? exe_base : comm);
        m_selectedIsProtected = (pol == tinexus::platform::KillPolicy::Blocked);
        m_selectedRequiresWarning = (pol == tinexus::platform::KillPolicy::StrongWarning);
        m_selectedKillPolicy = (pol == tinexus::platform::KillPolicy::Blocked)
            ? QStringLiteral("blocked")
            : (pol == tinexus::platform::KillPolicy::StrongWarning ? QStringLiteral("warn") : QStringLiteral("allow"));
    }
    emit selectionChanged();
}

void MonitorBridge::openKillDialog(bool force) {
    if (m_selectedPid <= 0) return;
    clearActionError();
    if (m_selectedStartTime == 0) {
        ProcessController::read_process_starttime(m_selectedPid, m_selectedStartTime);
    }
    m_killModalForce = force;
    m_killModalOpen = true;
    emit killModalChanged();
}

void MonitorBridge::closeKillDialog() {
    m_killModalOpen = false;
    emit killModalChanged();
}

bool MonitorBridge::confirmKillProcess() {
    if (m_selectedPid <= 0) return false;

    std::string exe_base, cmd_base, comm;
    tinexus::platform::PlatformServices::read_pid_names(m_selectedPid, exe_base, cmd_base, comm);
    const auto livePolicy = tinexus::platform::PlatformServices::classify_kill_policy(
        m_selectedPid, exe_base, cmd_base, comm, m_selfPid);
    if (livePolicy == tinexus::platform::KillPolicy::Blocked) {
        log::warn("[ActivityMonitor] Attempt to terminate protected PID {} rejected by safety boundary", m_selectedPid);
        setActionError(QStringLiteral("Protected system process (PID %1) cannot be terminated.").arg(m_selectedPid));
        closeKillDialog();
        return false;
    }

    log::info("[ActivityMonitor] Terminating PID {} ({}) force={}",
              m_selectedPid, m_selectedProcessName.toStdString(), m_killModalForce);

    std::string errMsg;
    const bool ok = ProcessController::terminate_process_verified(
        m_selectedPid, m_selectedStartTime, m_killModalForce, m_selfPid, errMsg);
    closeKillDialog();
    if (!ok) {
        setActionError(QString::fromStdString(errMsg));
    } else {
        clearActionError();
    }
    QTimer::singleShot(180, this, &MonitorBridge::refresh);
    return ok;
}

bool MonitorBridge::suspendSelectedProcess() {
    if (m_selectedPid <= 0) return false;
    std::string errMsg;
    const bool ok = ProcessController::suspend_process_verified(
        m_selectedPid, m_selectedStartTime, m_selfPid, errMsg);
    if (!ok) {
        setActionError(QString::fromStdString(errMsg));
    } else {
        clearActionError();
    }
    QTimer::singleShot(150, this, &MonitorBridge::refresh);
    return ok;
}

bool MonitorBridge::resumeSelectedProcess() {
    if (m_selectedPid <= 0) return false;
    std::string errMsg;
    const bool ok = ProcessController::resume_process_verified(
        m_selectedPid, m_selectedStartTime, m_selfPid, errMsg);
    if (!ok) {
        setActionError(QString::fromStdString(errMsg));
    } else {
        clearActionError();
    }
    QTimer::singleShot(150, this, &MonitorBridge::refresh);
    return ok;
}

QVariantMap MonitorBridge::inspectProcess(int pid) {
    if (pid <= 0) return {};
    selectProcess(pid);

    QVariantMap detail;
    for (const auto& proc : m_cachedProcesses) {
        if (proc.pid == pid) {
            detail[QStringLiteral("pid")] = proc.pid;
            detail[QStringLiteral("ppid")] = proc.ppid;
            detail[QStringLiteral("startTime")] = static_cast<qulonglong>(proc.start_time_ticks);
            detail[QStringLiteral("name")] = QString::fromStdString(proc.name);
            detail[QStringLiteral("cmdline")] = QString::fromStdString(proc.cmdline);
            detail[QStringLiteral("iconName")] = QString::fromStdString(proc.icon_name);
            detail[QStringLiteral("hasAppIcon")] = proc.has_app_icon;
            detail[QStringLiteral("user")] = QString::fromStdString(proc.user);
            detail[QStringLiteral("threads")] = static_cast<int>(proc.threads);
            detail[QStringLiteral("state")] = QString::fromStdString(proc.state_str);
            detail[QStringLiteral("cpuStr")] = QString::asprintf("%.1f%%", static_cast<double>(proc.cpu_percent));
            detail[QStringLiteral("rssStr")] = formatBytes(proc.rss_bytes);
            detail[QStringLiteral("diskStr")] = proc.has_io_permission
                ? QStringLiteral("R: %1  W: %2").arg(formatRate(proc.read_bytes_sec), formatRate(proc.write_bytes_sec))
                : QStringLiteral("Restricted (non-owner)");
            detail[QStringLiteral("energyImpact")] = QString::fromStdString(proc.energy_impact);
            detail[QStringLiteral("isSystem")] = proc.is_system_daemon;
            detail[QStringLiteral("isProtected")] = proc.is_protected;
            detail[QStringLiteral("killPolicy")] = QString::fromStdString(proc.kill_policy);
            break;
        }
    }

    int fdCount = -1;
    char fdPath[64];
    std::snprintf(fdPath, sizeof(fdPath), "/proc/%d/fd", pid);
    if (DIR* d = opendir(fdPath)) {
        fdCount = 0;
        while (struct dirent* e = readdir(d)) {
            if (e->d_name[0] != '.') ++fdCount;
        }
        closedir(d);
    }
    detail[QStringLiteral("openFds")] = (fdCount >= 0) ? QString::number(fdCount) : QStringLiteral("Restricted");

    m_inspectedProcess = detail;
    m_inspectModalOpen = !detail.isEmpty();
    emit inspectModalChanged();
    return detail;
}

void MonitorBridge::closeInspectModal() {
    if (m_inspectModalOpen) {
        m_inspectModalOpen = false;
        emit inspectModalChanged();
    }
}

bool MonitorBridge::restartService(const QString& name) {
    const std::string sname = name.toStdString();
    log::info("[ActivityMonitor] Restart requested for platform service {}", sname);

    for (const auto& s : m_cachedServices) {
        if (s.name == sname) {
            if (s.is_protected || !s.can_restart || s.id.empty()) {
                log::warn("[ActivityMonitor] Restart for service {} blocked/unavailable (not supervised as non-critical in serviced)", sname);
                setActionError(QStringLiteral("Cannot restart %1: not supervised for safe restart by tinexus-serviced.").arg(name));
                return false;
            }
            const std::string resp = queryServicedSocket("restart " + s.id + "\n");
            if (resp.rfind("OK ", 0) == 0) {
                clearActionError();
                QTimer::singleShot(250, this, &MonitorBridge::refresh);
                return true;
            }
            setActionError(resp.empty()
                ? QStringLiteral("tinexus-serviced control socket unreachable; cannot restart %1.").arg(name)
                : QStringLiteral("Service restart refused: %1").arg(QString::fromStdString(resp).trimmed()));
            return false;
        }
    }
    setActionError(QStringLiteral("Unknown service: %1").arg(name));
    return false;
}

void MonitorBridge::copyText(const QString& text) {
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

QString MonitorBridge::formatBytes(uint64_t bytes) {
    if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        return QString::asprintf("%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    if (bytes >= 1024ULL * 1024ULL) {
        return QString::asprintf("%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    if (bytes >= 1024ULL) {
        return QString::asprintf("%.0f KB", static_cast<double>(bytes) / 1024.0);
    }
    return QString::asprintf("%lu B", static_cast<unsigned long>(bytes));
}

QString MonitorBridge::formatRate(uint64_t bytesSec) {
    if (bytesSec >= 1024ULL * 1024ULL) {
        return QString::asprintf("%.1f MB/s", static_cast<double>(bytesSec) / (1024.0 * 1024.0));
    }
    return QString::asprintf("%.0f KB/s", static_cast<double>(bytesSec) / 1024.0);
}

} // namespace tinexus::monitor
