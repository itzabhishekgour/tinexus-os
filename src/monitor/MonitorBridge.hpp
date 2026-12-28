// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QtCore/QObject>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtCore/QTimer>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include "ProcessListModel.hpp"
#include "monitor/resource_monitor.hpp"
#include "monitor/process_controller.hpp"
#include "common/PlatformServices.hpp"

namespace tinexus::monitor {

class MonitorBridge : public QObject {
    Q_OBJECT

    // CPU & Thermal
    Q_PROPERTY(qreal cpuUsage READ cpuUsage NOTIFY telemetryChanged)
    Q_PROPERTY(qreal cpuTemperature READ cpuTemperature NOTIFY telemetryChanged)
    Q_PROPERTY(QString cpuTemperatureStr READ cpuTemperatureStr NOTIFY telemetryChanged)
    Q_PROPERTY(int cpuCoresCount READ cpuCoresCount NOTIFY telemetryChanged)
    Q_PROPERTY(QString cpuModel READ cpuModel NOTIFY telemetryChanged)
    Q_PROPERTY(QString cpuFreqStr READ cpuFreqStr NOTIFY telemetryChanged)
    Q_PROPERTY(QString uptimeStr READ uptimeStr NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList cpuHistory READ cpuHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList coreUsages READ coreUsages NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList coreHistories READ coreHistories NOTIFY historyChanged)

    // Memory (RAM + Cached + Swap)
    Q_PROPERTY(qulonglong memUsedBytes READ memUsedBytes NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong memTotalBytes READ memTotalBytes NOTIFY telemetryChanged)
    Q_PROPERTY(QString memUsedGb READ memUsedGb NOTIFY telemetryChanged)
    Q_PROPERTY(QString memTotalGb READ memTotalGb NOTIFY telemetryChanged)
    Q_PROPERTY(QString memCachedGb READ memCachedGb NOTIFY telemetryChanged)
    Q_PROPERTY(QString memSwapUsedGb READ memSwapUsedGb NOTIFY telemetryChanged)
    Q_PROPERTY(QString memSwapTotalGb READ memSwapTotalGb NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong memSwapTotalBytes READ memSwapTotalBytes NOTIFY telemetryChanged)
    Q_PROPERTY(qreal memUsagePct READ memUsagePct NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList memHistory READ memHistory NOTIFY historyChanged)

    // Disk I/O & Root Filesystem
    Q_PROPERTY(QString diskReadRate READ diskReadRate NOTIFY telemetryChanged)
    Q_PROPERTY(QString diskWriteRate READ diskWriteRate NOTIFY telemetryChanged)
    Q_PROPERTY(QString diskTotalRate READ diskTotalRate NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong diskReadBytesSec READ diskReadBytesSec NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong diskWriteBytesSec READ diskWriteBytesSec NOTIFY telemetryChanged)
    Q_PROPERTY(uint diskIops READ diskIops NOTIFY telemetryChanged)
    Q_PROPERTY(QString rootTotalGb READ rootTotalGb NOTIFY telemetryChanged)
    Q_PROPERTY(QString rootUsedGb READ rootUsedGb NOTIFY telemetryChanged)
    Q_PROPERTY(QString rootAvailGb READ rootAvailGb NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong rootTotalBytes READ rootTotalBytes NOTIFY telemetryChanged)
    Q_PROPERTY(qreal rootUsagePct READ rootUsagePct NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList diskHistory READ diskHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList diskReadHistory READ diskReadHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList diskWriteHistory READ diskWriteHistory NOTIFY historyChanged)

    // Network I/O
    Q_PROPERTY(QString netRxRate READ netRxRate NOTIFY telemetryChanged)
    Q_PROPERTY(QString netTxRate READ netTxRate NOTIFY telemetryChanged)
    Q_PROPERTY(QString netTotalRate READ netTotalRate NOTIFY telemetryChanged)
    Q_PROPERTY(QString netActiveInterface READ netActiveInterface NOTIFY telemetryChanged)
    Q_PROPERTY(bool netConnected READ netConnected NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong netRxBytesSec READ netRxBytesSec NOTIFY telemetryChanged)
    Q_PROPERTY(qulonglong netTxBytesSec READ netTxBytesSec NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList netHistory READ netHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList netRxHistory READ netRxHistory NOTIFY historyChanged)
    Q_PROPERTY(QVariantList netTxHistory READ netTxHistory NOTIFY historyChanged)

    // GPU Telemetry
    Q_PROPERTY(QString gpuVendor READ gpuVendor NOTIFY telemetryChanged)
    Q_PROPERTY(QString gpuDeviceName READ gpuDeviceName NOTIFY telemetryChanged)
    Q_PROPERTY(QString gpuDriver READ gpuDriver NOTIFY telemetryChanged)
    Q_PROPERTY(QString gpuTelemetryStatus READ gpuTelemetryStatus NOTIFY telemetryChanged)
    Q_PROPERTY(qreal gpuBusyPct READ gpuBusyPct NOTIFY telemetryChanged)
    Q_PROPERTY(bool gpuAvailable READ gpuAvailable NOTIFY telemetryChanged)
    Q_PROPERTY(QVariantList gpuHistory READ gpuHistory NOTIFY historyChanged)

    // Power / Battery
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY telemetryChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY telemetryChanged)
    Q_PROPERTY(QString powerStatus READ powerStatus NOTIFY telemetryChanged)
    Q_PROPERTY(qreal powerWatts READ powerWatts NOTIFY telemetryChanged)

    // Processes & Selection
    Q_PROPERTY(QAbstractItemModel* processModel READ processModel CONSTANT)
    Q_PROPERTY(int processCount READ processCount NOTIFY processesChanged)
    Q_PROPERTY(int totalProcessCount READ totalProcessCount NOTIFY processesChanged)
    Q_PROPERTY(QVariantList processes READ processes NOTIFY processesChanged)

    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
    Q_PROPERTY(int category READ category WRITE setCategory NOTIFY filterChanged)
    Q_PROPERTY(QString sortColumn READ sortColumn WRITE setSortColumn NOTIFY filterChanged)
    Q_PROPERTY(bool sortAscending READ sortAscending WRITE setSortAscending NOTIFY filterChanged)
    Q_PROPERTY(bool treeMode READ treeMode WRITE setTreeMode NOTIFY filterChanged)

    Q_PROPERTY(int selectedPid READ selectedPid NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedProcessName READ selectedProcessName NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedIsProtected READ selectedIsProtected NOTIFY selectionChanged)
    Q_PROPERTY(bool selectedRequiresWarning READ selectedRequiresWarning NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedKillPolicy READ selectedKillPolicy NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedState READ selectedState NOTIFY selectionChanged)

    Q_PROPERTY(bool killModalOpen READ killModalOpen NOTIFY killModalChanged)
    Q_PROPERTY(bool killModalForce READ killModalForce NOTIFY killModalChanged)
    Q_PROPERTY(QString actionError READ actionError NOTIFY actionErrorChanged)

    Q_PROPERTY(bool inspectModalOpen READ inspectModalOpen NOTIFY inspectModalChanged)
    Q_PROPERTY(QVariantMap inspectedProcess READ inspectedProcess NOTIFY inspectModalChanged)

    Q_PROPERTY(QVariantList services READ services NOTIFY servicesChanged)

    Q_PROPERTY(int activeTab READ activeTab WRITE setActiveTab NOTIFY activeTabChanged)
    Q_PROPERTY(bool isVisible READ isVisible WRITE setIsVisible NOTIFY isVisibleChanged)

    Q_PROPERTY(bool darkMode READ darkMode NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentColor READ accentColor NOTIFY appearanceChanged)
    Q_PROPERTY(int accentIndex READ accentIndex NOTIFY appearanceChanged)
    Q_PROPERTY(QString accentBtnText READ accentBtnText NOTIFY appearanceChanged)

public:
    explicit MonitorBridge(QObject* parent = nullptr);
    ~MonitorBridge() override;

    int activeTab() const { return m_activeTab; }
    void setActiveTab(int tab);

    bool isVisible() const { return m_isVisible; }
    void setIsVisible(bool v);

    qreal cpuUsage() const { return m_cpuUsage; }
    qreal cpuTemperature() const { return m_cpuTemperature; }
    QString cpuTemperatureStr() const { return m_cpuTemperatureStr; }
    int cpuCoresCount() const { return m_cpuCoresCount; }
    QString cpuModel() const { return m_cpuModel; }
    QString cpuFreqStr() const { return m_cpuFreqStr; }
    QString uptimeStr() const { return m_uptimeStr; }
    QVariantList cpuHistory() const { return m_cpuHistory; }
    QVariantList coreUsages() const { return m_coreUsages; }
    QVariantList coreHistories() const { return m_coreHistories; }

    qulonglong memUsedBytes() const { return m_memUsedBytes; }
    qulonglong memTotalBytes() const { return m_memTotalBytes; }
    QString memUsedGb() const { return m_memUsedGb; }
    QString memTotalGb() const { return m_memTotalGb; }
    QString memCachedGb() const { return m_memCachedGb; }
    QString memSwapUsedGb() const { return m_memSwapUsedGb; }
    QString memSwapTotalGb() const { return m_memSwapTotalGb; }
    qulonglong memSwapTotalBytes() const { return m_memSwapTotalBytes; }
    qreal memUsagePct() const { return m_memUsagePct; }
    QVariantList memHistory() const { return m_memHistory; }

    QString diskReadRate() const { return m_diskReadRate; }
    QString diskWriteRate() const { return m_diskWriteRate; }
    QString diskTotalRate() const { return m_diskTotalRate; }
    qulonglong diskReadBytesSec() const { return m_diskReadBytesSec; }
    qulonglong diskWriteBytesSec() const { return m_diskWriteBytesSec; }
    uint diskIops() const { return m_diskIops; }
    QString rootTotalGb() const { return m_rootTotalGb; }
    QString rootUsedGb() const { return m_rootUsedGb; }
    QString rootAvailGb() const { return m_rootAvailGb; }
    qulonglong rootTotalBytes() const { return m_rootTotalBytes; }
    qreal rootUsagePct() const { return m_rootUsagePct; }
    QVariantList diskHistory() const { return m_diskHistory; }
    QVariantList diskReadHistory() const { return m_diskReadHistory; }
    QVariantList diskWriteHistory() const { return m_diskWriteHistory; }

    QString netRxRate() const { return m_netRxRate; }
    QString netTxRate() const { return m_netTxRate; }
    QString netTotalRate() const { return m_netTotalRate; }
    QString netActiveInterface() const { return m_netActiveInterface; }
    bool netConnected() const { return m_netConnected; }
    qulonglong netRxBytesSec() const { return m_netRxBytesSec; }
    qulonglong netTxBytesSec() const { return m_netTxBytesSec; }
    QVariantList netHistory() const { return m_netHistory; }
    QVariantList netRxHistory() const { return m_netRxHistory; }
    QVariantList netTxHistory() const { return m_netTxHistory; }

    QString gpuVendor() const { return m_gpuVendor; }
    QString gpuDeviceName() const { return m_gpuDeviceName; }
    QString gpuDriver() const { return m_gpuDriver; }
    QString gpuTelemetryStatus() const { return m_gpuTelemetryStatus; }
    qreal gpuBusyPct() const { return m_gpuBusyPct; }
    bool gpuAvailable() const { return m_gpuBusyPct >= 0.0; }
    QVariantList gpuHistory() const { return m_gpuHistory; }

    bool hasBattery() const { return m_hasBattery; }
    int batteryPercent() const { return m_batteryPercent; }
    QString powerStatus() const { return m_powerStatus; }
    qreal powerWatts() const { return m_powerWatts; }

    QAbstractItemModel* processModel() { return &m_processModel; }
    int processCount() const { return m_processModel.rowCount(); }
    int totalProcessCount() const { return m_totalProcessCount; }
    QVariantList processes() const;

    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString& q);

    int category() const { return m_category; }
    void setCategory(int cat);

    QString sortColumn() const { return m_sortColumn; }
    void setSortColumn(const QString& col);

    bool sortAscending() const { return m_sortAscending; }
    void setSortAscending(bool asc);

    bool treeMode() const { return m_treeMode; }
    void setTreeMode(bool enabled);

    int selectedPid() const { return m_selectedPid; }
    QString selectedProcessName() const { return m_selectedProcessName; }
    bool selectedIsProtected() const { return m_selectedIsProtected; }
    bool selectedRequiresWarning() const { return m_selectedRequiresWarning; }
    QString selectedKillPolicy() const { return m_selectedKillPolicy; }
    QString selectedState() const { return m_selectedState; }

    bool killModalOpen() const { return m_killModalOpen; }
    bool killModalForce() const { return m_killModalForce; }
    QString actionError() const { return m_actionError; }

    bool inspectModalOpen() const { return m_inspectModalOpen; }
    QVariantMap inspectedProcess() const { return m_inspectedProcess; }

    QVariantList services() const { return m_services; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void selectProcess(int pid);
    Q_INVOKABLE void toggleSort(const QString& col);
    Q_INVOKABLE void openKillDialog(bool force);
    Q_INVOKABLE void closeKillDialog();
    Q_INVOKABLE bool confirmKillProcess();
    Q_INVOKABLE bool suspendSelectedProcess();
    Q_INVOKABLE bool resumeSelectedProcess();
    Q_INVOKABLE void clearActionError();
    Q_INVOKABLE QVariantMap inspectProcess(int pid);
    Q_INVOKABLE void closeInspectModal();
    Q_INVOKABLE bool restartService(const QString& name);
    Q_INVOKABLE void copyText(const QString& text);

    bool darkMode() const { return m_darkMode; }
    QString accentColor() const { return m_accentColor; }
    int accentIndex() const { return m_accentIndex; }
    QString accentBtnText() const { return m_accentBtnText; }

public slots:
    void reloadAppearance();

signals:
    void appearanceChanged();
    void telemetryChanged();
    void historyChanged();
    void processesChanged();
    void filterChanged();
    void selectionChanged();
    void killModalChanged();
    void actionErrorChanged();
    void inspectModalChanged();
    void servicesChanged();
    void activeTabChanged();
    void isVisibleChanged();

private:
    void refreshSync(bool collectProcs, bool collectServices);
    void applySnapshot(const SystemSnapshot& snap, const CollectOptions& opts);
    void applyServicesList(const std::vector<tinexus::platform::ServiceInfo>& svcs);
    void updateProcessesList();
    void setActionError(const QString& err);
    void refreshSelectionMeta();
    static QString formatBytes(uint64_t bytes);
    static QString formatRate(uint64_t bytesSec);
    static void appendRing(QVariantList& ring, qreal value, int maxLen = 60);

    qreal m_cpuUsage{0.0};
    qreal m_cpuTemperature{-1.0};
    QString m_cpuTemperatureStr;
    int m_cpuCoresCount{1};
    QString m_cpuModel;
    QString m_cpuFreqStr;
    QString m_uptimeStr;
    QVariantList m_cpuHistory;
    QVariantList m_coreUsages;
    std::vector<QVariantList> m_coreHistoryRings;
    QVariantList m_coreHistories;

    qulonglong m_memUsedBytes{0};
    qulonglong m_memTotalBytes{0};
    qulonglong m_memSwapTotalBytes{0};
    QString m_memUsedGb{"0.0 GB"};
    QString m_memTotalGb{"0.0 GB"};
    QString m_memCachedGb{"0.0 GB"};
    QString m_memSwapUsedGb{"0.0 GB"};
    QString m_memSwapTotalGb{"0.0 GB"};
    qreal m_memUsagePct{0.0};
    QVariantList m_memHistory;

    QString m_diskReadRate{"0 KB/s"};
    QString m_diskWriteRate{"0 KB/s"};
    QString m_diskTotalRate{"0 KB/s"};
    qulonglong m_diskReadBytesSec{0};
    qulonglong m_diskWriteBytesSec{0};
    uint m_diskIops{0};
    QString m_rootTotalGb{"0.0 GB"};
    QString m_rootUsedGb{"0.0 GB"};
    QString m_rootAvailGb{"0.0 GB"};
    qulonglong m_rootTotalBytes{0};
    qreal m_rootUsagePct{0.0};
    QVariantList m_diskHistory;
    QVariantList m_diskReadHistory;
    QVariantList m_diskWriteHistory;

    QString m_netRxRate{"0 KB/s"};
    QString m_netTxRate{"0 KB/s"};
    QString m_netTotalRate{"0 KB/s"};
    QString m_netActiveInterface;
    bool m_netConnected{false};
    qulonglong m_netRxBytesSec{0};
    qulonglong m_netTxBytesSec{0};
    QVariantList m_netHistory;
    QVariantList m_netRxHistory;
    QVariantList m_netTxHistory;

    QString m_gpuVendor{"Integrated DRM"};
    QString m_gpuDeviceName{"DRM Scanout Graphics"};
    QString m_gpuDriver{"modesetting"};
    QString m_gpuTelemetryStatus{"Direct Scanout"};
    qreal m_gpuBusyPct{-1.0};
    QVariantList m_gpuHistory;

    bool m_hasBattery{false};
    int m_batteryPercent{100};
    QString m_powerStatus{"AC Powered"};
    qreal m_powerWatts{0.0};

    std::vector<ProcessInfo> m_cachedProcesses;
    int m_totalProcessCount{0};
    ProcessListModel m_processModel;

    QString m_searchQuery;
    int m_category{0}; // 0: All, 1: My Processes, 2: System
    QString m_sortColumn{"cpu"};
    bool m_sortAscending{false};
    bool m_treeMode{false};

    int m_selectedPid{-1};
    uint64_t m_selectedStartTime{0};
    QString m_selectedProcessName;
    bool m_selectedIsProtected{false};
    bool m_selectedRequiresWarning{false};
    QString m_selectedKillPolicy{QStringLiteral("allow")};
    QString m_selectedState;

    bool m_killModalOpen{false};
    bool m_killModalForce{false};
    QString m_actionError;

    bool m_inspectModalOpen{false};
    QVariantMap m_inspectedProcess;

    QVariantList m_services;

    int m_activeTab{0};
    bool m_isVisible{true};

    pid_t m_selfPid{0};
    uid_t m_currentUid{0};
    std::vector<tinexus::platform::ServiceInfo> m_cachedServices;
    std::shared_ptr<std::atomic<bool>> m_refreshing{std::make_shared<std::atomic<bool>>(false)};
    std::mutex m_workerMutex;
    std::condition_variable m_workerCv;
    bool m_workerPending{false};
    bool m_workerStop{false};
    CollectOptions m_workerOpts{};
    bool m_workerNeedServices{false};
    std::jthread m_workerThread;
    bool m_darkMode{true};
    QString m_accentColor{QStringLiteral("#4E88EB")};
    int m_accentIndex{0};
    QString m_accentBtnText{QStringLiteral("#191816")};
    QFileSystemWatcher m_settingsWatcher;
};

} // namespace tinexus::monitor
